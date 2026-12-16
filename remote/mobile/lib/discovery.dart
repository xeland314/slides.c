import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'models.dart';

const discoveryPort = 8766;
const _magic = 'C-SLIDES-DISCOVER';

/// Busca servidores slides-remote en la red local con un broadcast UDP.
Stream<DiscoveredServer> discoverServers({
  Duration timeout = const Duration(seconds: 3),
}) {
  final ctrl = StreamController<DiscoveredServer>();
  RawDatagramSocket? socket;
  Timer? resend, stop;
  final seen = <DiscoveredServer>{};

  void finish() {
    resend?.cancel();
    stop?.cancel();
    socket?.close();
    if (!ctrl.isClosed) ctrl.close();
  }

  Future<void> start() async {
    try {
      socket = await RawDatagramSocket.bind(InternetAddress.anyIPv4, 0);
      socket!.broadcastEnabled = true;
      socket!.listen((ev) {
        if (ev != RawSocketEvent.read) return;
        final dg = socket!.receive();
        if (dg == null) return;
        try {
          final j = jsonDecode(utf8.decode(dg.data)) as Map;
          if (j['app'] != 'c-slides-remote') return;
          final s = DiscoveredServer(
            j['name'] as String? ?? dg.address.address,
            dg.address.address,
            (j['port'] as num).toInt(),
          );
          if (seen.add(s)) ctrl.add(s);
        } catch (_) {}
      });
      void send() => socket?.send(
        utf8.encode(_magic),
        InternetAddress('255.255.255.255'),
        discoveryPort,
      );
      send();
      // UDP puede perderse: se repite un par de veces
      resend = Timer.periodic(const Duration(milliseconds: 800), (_) => send());
      stop = Timer(timeout, finish);
    } catch (e) {
      if (!ctrl.isClosed) ctrl.addError(e);
      finish();
    }
  }

  ctrl.onListen = start;
  ctrl.onCancel = finish;
  return ctrl.stream;
}
