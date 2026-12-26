import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'package:http/http.dart' as http;

import 'models.dart';

class ApiException implements Exception {
  final int status;
  final String message;
  final SlidesStatus? slides; // estado devuelto junto al error, si lo hay
  const ApiException(this.status, this.message, [this.slides]);

  bool get unauthorized => status == 401;
  bool get slidesNotRunning => status == 503;

  @override
  String toString() => message;
}

/// Normaliza lo que escribe el usuario → URL base sin barra final:
/// - "192.168.1.5" o "192.168.1.5:9000" (sin esquema): http y, si no hay
///   puerto, el de slides-remote (8765).
/// - URL con esquema ("https://x.trycloudflare.com"): se respeta tal cual; sin
///   puerto usa el del esquema (443/80), como un túnel o un proxy inverso.
String normalizeBaseUrl(String input, {int defaultPort = 8765}) {
  var s = input.trim();
  if (s.isEmpty) return s;
  final bare = !s.contains('://');
  if (bare) s = 'http://$s';
  final uri = Uri.tryParse(s);
  if (uri == null || uri.host.isEmpty) return '';
  final port = uri.hasPort ? uri.port : (bare ? defaultPort : null);
  return Uri(scheme: uri.scheme, host: uri.host, port: port).toString();
}

/// Cliente del servidor slides-remote (Go).
class RemoteApi {
  final String baseUrl;
  final String? token;
  final http.Client _client;

  RemoteApi(this.baseUrl, {this.token, http.Client? client})
    : _client = client ?? http.Client();

  static const _timeout = Duration(seconds: 6);

  Map<String, String> get _headers => {
    'Content-Type': 'application/json',
    if (token != null) 'Authorization': 'Bearer $token',
  };

  Uri _u(String path, [Map<String, String>? q]) =>
      Uri.parse('$baseUrl$path').replace(queryParameters: q);

  Future<dynamic> _decode(http.Response r) async {
    dynamic body;
    try {
      body = r.body.isEmpty ? null : jsonDecode(utf8.decode(r.bodyBytes));
    } catch (_) {
      body = null;
    }
    if (r.statusCode >= 200 && r.statusCode < 300) return body;
    final msg = body is Map && body['error'] is String
        ? body['error'] as String
        : 'Error HTTP ${r.statusCode}';
    final st = body is Map && body['status'] is Map
        ? SlidesStatus.fromJson((body['status'] as Map).cast<String, dynamic>())
        : null;
    throw ApiException(r.statusCode, msg, st);
  }

  Future<dynamic> _get(String path, [Map<String, String>? q]) async {
    try {
      final r = await _client
          .get(_u(path, q), headers: _headers)
          .timeout(_timeout);
      return await _decode(r);
    } on ApiException {
      rethrow;
    } catch (e) {
      throw ApiException(0, 'No se pudo conectar con el servidor');
    }
  }

  Future<dynamic> _post(String path, [Object? body]) async {
    try {
      final r = await _client
          .post(
            _u(path),
            headers: _headers,
            body: body == null ? null : jsonEncode(body),
          )
          .timeout(_timeout);
      return await _decode(r);
    } on ApiException {
      rethrow;
    } catch (e) {
      throw ApiException(0, 'No se pudo conectar con el servidor');
    }
  }

  /// Comprueba que en baseUrl hay un servidor slides-remote.
  Future<bool> ping() async {
    final j = await _get('/api/info');
    return j is Map && j['app'] == 'c-slides-remote';
  }

  /// Empareja con el PIN que muestra el servidor y devuelve el token.
  Future<String> pair(String pin, String deviceName) async {
    final j = await _post('/api/pair', {'pin': pin, 'device': deviceName});
    return (j as Map)['token'] as String;
  }

  Future<void> unpair() => _post('/api/unpair');

  Future<SlidesStatus> status() async =>
      SlidesStatus.fromJson((await _get('/api/status') as Map).cast());

  Future<SlidesStatus> command(String action, {int? slide}) async {
    final j = await _post('/api/command', {'action': action, 'slide': ?slide});
    return SlidesStatus.fromJson((j as Map).cast());
  }

  /// Miniatura JPG de la diapositiva [slide]: completa o, con [step], tras esas
  /// pausas. Falla si la presentación cambió y
  /// ya no corresponde a [rev].
  Future<Uint8List> preview(int slide, int width, int rev, {int? step}) async {
    try {
      final r = await _client
          .get(
            _u('/api/preview', {
              'slide': '$slide',
              'width': '$width',
              if (step != null) 'step': '$step',
            }),
            headers: _headers,
          )
          .timeout(_timeout);
      if (r.statusCode != 200) await _decode(r);
      if (r.headers['x-slides-rev'] != '$rev') {
        throw const ApiException(0, 'La presentación cambió');
      }
      return r.bodyBytes;
    } on ApiException {
      rethrow;
    } catch (e) {
      throw const ApiException(0, 'No se pudo conectar con el servidor');
    }
  }

  Future<PresentationList> presentations({bool refresh = false}) async {
    final j = (await _get(
      '/api/presentations',
      refresh ? {'refresh': '1'} : null,
    ) as Map).cast<String, dynamic>();
    final items = (j['items'] as List)
        .map((e) => Presentation.fromJson((e as Map).cast()))
        .toList();
    return PresentationList(j['root'] as String? ?? '', items);
  }

  Future<SlidesStatus> open(String path) async => SlidesStatus.fromJson(
    (await _post('/api/open', {'path': path}) as Map).cast<String, dynamic>(),
  );

  Future<List<RecentItem>> recent() async {
    final j = await _get('/api/recent') as Map;
    return (j['items'] as List)
        .map((e) => RecentItem.fromJson((e as Map).cast()))
        .toList();
  }

  /// Estado en vivo (Server-Sent Events). Reconecta solo; emite
  /// [SlidesStatus.offline] mientras no hay conexión y un [ApiException] 401 si
  /// el dispositivo deja de estar emparejado.
  Stream<SlidesStatus> events() {
    late StreamController<SlidesStatus> ctrl;
    http.Client? client;
    var cancelled = false;

    Future<void> loop() async {
      var backoff = const Duration(milliseconds: 500);
      while (!cancelled) {
        client = http.Client();
        try {
          final req = http.Request('GET', _u('/api/events'));
          req.headers.addAll(_headers);
          final resp = await client!.send(req).timeout(_timeout);
          if (resp.statusCode == 401) {
            ctrl.addError(const ApiException(401, 'Dispositivo no emparejado'));
            return;
          }
          if (resp.statusCode != 200) {
            throw ApiException(resp.statusCode, 'HTTP ${resp.statusCode}');
          }
          backoff = const Duration(milliseconds: 500);
          final data = StringBuffer();
          await for (final line
              in resp.stream
                  .transform(utf8.decoder)
                  .transform(const LineSplitter())
                  // Sin eventos ni pings en 40 s: la conexión está muerta
                  .timeout(const Duration(seconds: 40))) {
            if (cancelled) break;
            if (line.startsWith('data:')) {
              data.write(line.substring(5).trimLeft());
            } else if (line.isEmpty && data.isNotEmpty) {
              final j = jsonDecode(data.toString()) as Map;
              data.clear();
              ctrl.add(SlidesStatus.fromJson(j.cast()));
            }
          }
        } catch (_) {
          // cae a reintento
        } finally {
          client?.close();
        }
        if (cancelled) return;
        ctrl.add(SlidesStatus.offline);
        await Future.delayed(backoff);
        if (backoff < const Duration(seconds: 5)) backoff *= 2;
      }
    }

    ctrl = StreamController<SlidesStatus>(
      onListen: loop,
      onCancel: () {
        cancelled = true;
        client?.close();
      },
    );
    return ctrl.stream;
  }

  void close() => _client.close();
}
