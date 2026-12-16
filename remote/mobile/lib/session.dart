import 'package:shared_preferences/shared_preferences.dart';

/// Servidor emparejado guardado en el dispositivo.
class Session {
  final String baseUrl;
  final String token;
  const Session(this.baseUrl, this.token);

  static const _kUrl = 'server_url';
  static const _kToken = 'server_token';
  static const _kLastUrl = 'last_url';

  static Future<Session?> load() async {
    final p = await SharedPreferences.getInstance();
    final url = p.getString(_kUrl);
    final tok = p.getString(_kToken);
    if (url == null || tok == null) return null;
    return Session(url, tok);
  }

  Future<void> save() async {
    final p = await SharedPreferences.getInstance();
    await p.setString(_kUrl, baseUrl);
    await p.setString(_kToken, token);
    await p.setString(_kLastUrl, baseUrl);
  }

  static Future<void> clear() async {
    final p = await SharedPreferences.getInstance();
    await p.remove(_kUrl);
    await p.remove(_kToken);
  }

  /// Último servidor usado, para rellenar el formulario de conexión.
  static Future<String?> lastUrl() async =>
      (await SharedPreferences.getInstance()).getString(_kLastUrl);
}
