import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../api.dart';
import '../discovery.dart';
import '../main.dart';
import '../models.dart';
import '../session.dart';
import 'remote_screen.dart';

/// Busca el servidor en la red (o se escribe a mano) y lo empareja con el PIN.
class ConnectScreen extends StatefulWidget {
  final String? message; // p. ej. "El servidor revocó este dispositivo"
  const ConnectScreen({super.key, this.message});

  @override
  State<ConnectScreen> createState() => _ConnectScreenState();
}

class _ConnectScreenState extends State<ConnectScreen> {
  final _url = TextEditingController();
  final _pin = TextEditingController();
  final _name = TextEditingController(text: 'Mi móvil');
  final _found = <DiscoveredServer>[];
  StreamSubscription<DiscoveredServer>? _scan;
  bool _scanning = false;
  bool _busy = false;
  String? _error;

  @override
  void initState() {
    super.initState();
    _error = widget.message;
    Session.lastUrl().then((u) {
      if (u != null && _url.text.isEmpty && mounted) _url.text = u;
    });
    _discover();
  }

  @override
  void dispose() {
    _scan?.cancel();
    _url.dispose();
    _pin.dispose();
    _name.dispose();
    super.dispose();
  }

  void _discover() {
    _scan?.cancel();
    setState(() {
      _found.clear();
      _scanning = true;
    });
    _scan = discoverServers().listen(
      (s) => setState(() {
        _found.add(s);
        if (_url.text.isEmpty || _found.length == 1) _url.text = s.url;
      }),
      onError: (_) {},
      onDone: () {
        if (mounted) setState(() => _scanning = false);
      },
    );
  }

  Future<void> _pair() async {
    final base = normalizeBaseUrl(_url.text);
    final pin = _pin.text.trim();
    if (base.isEmpty) {
      setState(() => _error = 'Escribe la dirección del servidor');
      return;
    }
    if (pin.length < 4) {
      setState(() => _error = 'Escribe el PIN que muestra slides-remote');
      return;
    }
    setState(() {
      _busy = true;
      _error = null;
    });
    final api = RemoteApi(base);
    try {
      if (!await api.ping()) {
        throw const ApiException(0, 'Ese servidor no es slides-remote');
      }
      final token = await api.pair(pin, _name.text.trim());
      final session = Session(base, token);
      await session.save();
      if (!mounted) return;
      HapticFeedback.mediumImpact();
      Navigator.of(context).pushReplacement(
        MaterialPageRoute(builder: (_) => RemoteScreen(session: session)),
      );
    } on ApiException catch (e) {
      setState(() => _error = e.message);
    } finally {
      api.close();
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    return Scaffold(
      body: SafeArea(
        child: ListView(
          padding: const EdgeInsets.fromLTRB(24, 32, 24, 24),
          children: [
            Row(
              children: [
                ClipRRect(
                  borderRadius: BorderRadius.circular(14),
                  child: Image.asset(
                    'assets/logo.png',
                    width: 64,
                    height: 64,
                    filterQuality: FilterQuality.medium,
                    excludeFromSemantics: true, // el nombre está al lado
                  ),
                ),
                const SizedBox(width: 14),
                Expanded(
                  child: Text(
                    'C-Slides Remote',
                    style: t.headlineSmall?.copyWith(
                      fontWeight: FontWeight.w700,
                    ),
                  ),
                ),
              ],
            ),
            const SizedBox(height: 20),
            Text(
              'En el ordenador ejecuta  slides --remote presentacion.md  y '
              'después  slides-remote. Escribe aquí el PIN que imprime.',
              style: t.bodyMedium?.copyWith(color: kMuted, height: 1.4),
            ),
            const SizedBox(height: 28),
            Row(
              children: [
                Text('En tu red', style: t.titleSmall),
                const Spacer(),
                if (_scanning)
                  const SizedBox(
                    width: 16,
                    height: 16,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  )
                else
                  TextButton.icon(
                    onPressed: _discover,
                    icon: const Icon(Icons.refresh, size: 18),
                    label: const Text('Buscar'),
                  ),
              ],
            ),
            const SizedBox(height: 8),
            if (_found.isEmpty && !_scanning)
              Text(
                'No se encontró ningún servidor. Escribe su dirección abajo.',
                style: t.bodySmall?.copyWith(color: kMuted),
              ),
            for (final s in _found)
              Padding(
                padding: const EdgeInsets.only(bottom: 8),
                child: Card(
                  child: ListTile(
                    leading: const Icon(Icons.computer_rounded),
                    title: Text(s.name),
                    subtitle: Text('${s.host}:${s.port}'),
                    trailing: normalizeBaseUrl(_url.text) == s.url
                        ? const Icon(Icons.check_circle, color: kGold)
                        : null,
                    onTap: () => setState(() => _url.text = s.url),
                  ),
                ),
              ),
            const SizedBox(height: 20),
            TextField(
              controller: _url,
              keyboardType: TextInputType.url,
              autocorrect: false,
              decoration: const InputDecoration(
                labelText: 'Servidor',
                hintText: '192.168.1.20:8765 o https://…',
                prefixIcon: Icon(Icons.lan_outlined),
              ),
              onChanged: (_) => setState(() {}),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: _pin,
              keyboardType: TextInputType.number,
              inputFormatters: [
                FilteringTextInputFormatter.digitsOnly,
                LengthLimitingTextInputFormatter(6),
              ],
              style: t.titleLarge?.copyWith(letterSpacing: 8),
              decoration: const InputDecoration(
                labelText: 'PIN',
                prefixIcon: Icon(Icons.pin_outlined),
              ),
              onSubmitted: (_) => _pair(),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: _name,
              decoration: const InputDecoration(
                labelText: 'Nombre de este dispositivo',
                prefixIcon: Icon(Icons.smartphone),
              ),
            ),
            if (_error != null) ...[
              const SizedBox(height: 16),
              Text(
                _error!,
                style: t.bodyMedium?.copyWith(
                  color: Theme.of(context).colorScheme.error,
                ),
              ),
            ],
            const SizedBox(height: 24),
            SizedBox(
              height: 56,
              child: FilledButton(
                onPressed: _busy ? null : _pair,
                child: _busy
                    ? const SizedBox(
                        width: 22,
                        height: 22,
                        child: CircularProgressIndicator(strokeWidth: 2.5),
                      )
                    : const Text(
                        'Emparejar',
                        style: TextStyle(
                          fontSize: 16,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
