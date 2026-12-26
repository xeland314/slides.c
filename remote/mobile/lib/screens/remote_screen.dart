import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:wakelock_plus/wakelock_plus.dart';

import '../api.dart';
import '../main.dart';
import '../models.dart';
import '../preview.dart';
import '../session.dart';
import 'connect_screen.dart';
import 'presentations_screen.dart';

/// Mando: anterior/siguiente, salto a una diapositiva y notas del presentador.
class RemoteScreen extends StatefulWidget {
  final Session session;
  const RemoteScreen({super.key, required this.session});

  @override
  State<RemoteScreen> createState() => _RemoteScreenState();
}

class _RemoteScreenState extends State<RemoteScreen>
    with WidgetsBindingObserver {
  late final RemoteApi _api;
  late final PreviewCache _previews;
  StreamSubscription<SlidesStatus>? _events;
  SlidesStatus _st = SlidesStatus.offline;
  bool _connected = false; // hay respuesta del servidor
  bool _loaded = false;
  int _inFlight = 0; // comandos sin respuesta: no pisar la UI optimista

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _api = RemoteApi(widget.session.baseUrl, token: widget.session.token);
    _previews = PreviewCache(
      (slide, rev, step) => _api.preview(slide, 720, rev, step: step),
    );
    WakelockPlus.enable();
    _listen();
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _events?.cancel();
    _api.close();
    WakelockPlus.disable();
    super.dispose();
  }

  // En segundo plano se corta el stream; al volver se reabre
  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.paused) {
      _events?.cancel();
      _events = null;
    } else if (state == AppLifecycleState.resumed && _events == null) {
      _listen();
    }
  }

  void _listen() {
    _events?.cancel();
    _events = _api.events().listen(
      (st) {
        if (!mounted) return;
        setState(() {
          _loaded = true;
          if (st.running) _connected = true;
          if (_inFlight == 0) _st = st;
        });
        // Un estado offline puede ser "slides parado" o "servidor caído";
        // /api/status lo distingue
        if (!st.running) _probe();
      },
      onError: (e) {
        if (e is ApiException && e.unauthorized) _unpaired();
      },
    );
  }

  Future<void> _probe() async {
    try {
      await _api.status();
    } on ApiException catch (e) {
      if (!mounted) return;
      if (e.unauthorized) return _unpaired();
      setState(() => _connected = e.slidesNotRunning);
    }
  }

  void _unpaired() {
    Session.clear();
    if (!mounted) return;
    Navigator.of(context).pushAndRemoveUntil(
      MaterialPageRoute(
        builder: (_) => const ConnectScreen(
          message:
              'Este dispositivo ya no está emparejado. '
              'Vuelve a emparejarlo con el PIN.',
        ),
      ),
      (_) => false,
    );
  }

  Future<void> _command(String action, {int? slide}) async {
    if (!_st.hasPresentation) return;
    // Respuesta inmediata en pantalla; el servidor confirma después
    final expected = _st.after(action, slide: slide);
    if (expected == null && action != 'goto') {
      HapticFeedback.heavyImpact(); // tope: primera o última
      return;
    }
    HapticFeedback.selectionClick();
    setState(() {
      _st = expected ?? _st;
      _inFlight++;
    });
    try {
      final st = await _api.command(action, slide: slide);
      if (mounted && _inFlight == 1) setState(() => _st = st);
    } on ApiException catch (e) {
      if (e.unauthorized) return _unpaired();
      if (e.slides != null && mounted) setState(() => _st = e.slides!);
      _snack(e.message);
    } finally {
      if (mounted) setState(() => _inFlight--);
    }
  }

  void _snack(String msg) {
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(SnackBar(content: Text(msg)));
  }

  Future<void> _openPresentations() async {
    final st = await Navigator.of(context).push<SlidesStatus>(
      MaterialPageRoute(
        builder: (_) => PresentationsScreen(api: _api, current: _st),
      ),
    );
    if (st != null && mounted) setState(() => _st = st);
  }

  Future<void> _showGoto() async {
    final n = await showModalBottomSheet<int>(
      context: context,
      showDragHandle: true,
      backgroundColor: kSurface,
      isScrollControlled: true,
      builder: (ctx) => _GotoSheet(count: _st.count, current: _st.slide),
    );
    if (n != null) _command('goto', slide: n);
  }

  Future<void> _confirmUnpair() async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('¿Desemparejar?'),
        content: const Text(
          'Este móvil dejará de controlar las presentaciones hasta que lo '
          'vuelvas a emparejar con un PIN nuevo.',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('Cancelar'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('Desemparejar'),
          ),
        ],
      ),
    );
    if (ok != true) return;
    try {
      await _api.unpair();
    } catch (_) {
      // Sin conexión: se olvida igualmente en el móvil
    }
    _unpaired();
  }

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    return Scaffold(
      appBar: AppBar(
        titleSpacing: 20,
        title: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              _st.root.isEmpty ? 'C-Slides' : _st.root,
              style: t.titleMedium?.copyWith(fontWeight: FontWeight.w600),
            ),
            Row(
              children: [
                _Dot(
                  color: _st.running
                      ? Colors.greenAccent
                      : _connected
                      ? Colors.orangeAccent
                      : Colors.redAccent,
                ),
                const SizedBox(width: 6),
                Text(
                  _st.running
                      ? 'Conectado'
                      : _connected
                      ? 'Esperando a slides'
                      : (_loaded ? 'Sin conexión' : 'Conectando…'),
                  style: t.labelSmall?.copyWith(color: kMuted),
                ),
              ],
            ),
          ],
        ),
        actions: [
          IconButton(
            tooltip: 'Presentaciones',
            onPressed: _st.running ? _openPresentations : null,
            icon: const Icon(Icons.folder_open_rounded),
          ),
          PopupMenuButton<String>(
            onSelected: (v) {
              if (v == 'unpair') _confirmUnpair();
            },
            itemBuilder: (_) => [
              PopupMenuItem(
                enabled: false,
                child: Text(
                  widget.session.baseUrl,
                  style: t.bodySmall?.copyWith(color: kMuted),
                ),
              ),
              const PopupMenuItem(value: 'unpair', child: Text('Desemparejar')),
            ],
          ),
        ],
      ),
      body: SafeArea(
        child: !_st.running
            ? _OfflineView(connected: _connected, loaded: _loaded)
            : !_st.hasPresentation
            ? _NoPresentationView(onPick: _openPresentations)
            : _buildRemote(t),
      ),
    );
  }

  Widget _buildRemote(TextTheme t) {
    final progress = _st.count <= 1 ? 1.0 : _st.slide / (_st.count - 1);
    return Column(
      children: [
        Expanded(
          child: GestureDetector(
            behavior: HitTestBehavior.opaque,
            // Deslizar como en una pantalla táctil: a la izquierda avanza
            onHorizontalDragEnd: (d) {
              final v = d.primaryVelocity ?? 0;
              if (v < -250) _command('next');
              if (v > 250) _command('prev');
            },
            child: ListView(
              padding: const EdgeInsets.fromLTRB(20, 8, 20, 12),
              children: [
                InkWell(
                  borderRadius: BorderRadius.circular(8),
                  onTap: _openPresentations,
                  child: Padding(
                    padding: const EdgeInsets.symmetric(vertical: 4),
                    child: Row(
                      children: [
                        const Icon(
                          Icons.description_outlined,
                          size: 16,
                          color: kMuted,
                        ),
                        const SizedBox(width: 6),
                        Expanded(
                          child: Text(
                            _st.file,
                            overflow: TextOverflow.ellipsis,
                            style: t.bodySmall?.copyWith(color: kMuted),
                          ),
                        ),
                        const Icon(Icons.swap_horiz, size: 16, color: kMuted),
                      ],
                    ),
                  ),
                ),
                const SizedBox(height: 18),
                Row(
                  crossAxisAlignment: CrossAxisAlignment.baseline,
                  textBaseline: TextBaseline.alphabetic,
                  children: [
                    Text(
                      '${_st.slide + 1}',
                      style: t.displayLarge?.copyWith(
                        fontWeight: FontWeight.w800,
                        color: kGold,
                        fontFeatures: const [FontFeature.tabularFigures()],
                      ),
                    ),
                    const SizedBox(width: 8),
                    Text(
                      '/ ${_st.count}',
                      style: t.headlineSmall?.copyWith(color: kMuted),
                    ),
                    if (_st.steps > 0) ...[
                      const SizedBox(width: 14),
                      Text(
                        'parte ${_st.step + 1} de ${_st.steps + 1}',
                        style: t.bodyMedium?.copyWith(color: kMuted),
                      ),
                    ],
                  ],
                ),
                const SizedBox(height: 10),
                ClipRRect(
                  borderRadius: BorderRadius.circular(4),
                  child: TweenAnimationBuilder<double>(
                    tween: Tween(end: progress),
                    duration: const Duration(milliseconds: 250),
                    builder: (_, v, _) => LinearProgressIndicator(
                      value: v,
                      minHeight: 6,
                      backgroundColor: kSurfaceHigh,
                    ),
                  ),
                ),
                const SizedBox(height: 22),
                if (_st.rev != 0) ...[
                  Row(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Expanded(
                        flex: 3,
                        child: SlidePreview(
                          cache: _previews,
                          slide: _st.slide,
                          step: _st.part(_st.step),
                          rev: _st.rev,
                          label: 'Ahora',
                          active: true,
                        ),
                      ),
                      const SizedBox(width: 12),
                      Expanded(
                        flex: 2,
                        child: SlidePreview(
                          cache: _previews,
                          // Lo que saldrá al avanzar: otra parte u otra diapositiva
                          slide: _st.step < _st.steps
                              ? _st.slide
                              : _st.isLast
                              ? null
                              : _st.slide + 1,
                          step: _st.step < _st.steps
                              ? _st.part(_st.step + 1)
                              : null,
                          rev: _st.rev,
                          label: 'Siguiente',
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 22),
                ],
                AnimatedSwitcher(
                  duration: const Duration(milliseconds: 180),
                  layoutBuilder: (cur, prev) => Stack(
                    alignment: Alignment.topLeft,
                    children: [...prev, ?cur],
                  ),
                  child: Text(
                    _st.title.isEmpty ? ' ' : _st.title,
                    key: ValueKey('${_st.file}#${_st.slide}#${_st.title}'),
                    style: t.headlineSmall?.copyWith(
                      fontWeight: FontWeight.w600,
                      height: 1.25,
                    ),
                  ),
                ),
                const SizedBox(height: 20),
                _NotesCard(notes: _st.notes),
              ],
            ),
          ),
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: Row(
            children: [
              _SmallButton(
                icon: Icons.first_page_rounded,
                label: 'Inicio',
                onTap: _st.canPrev ? () => _command('first') : null,
              ),
              const SizedBox(width: 10),
              _SmallButton(
                icon: Icons.grid_view_rounded,
                label: 'Ir a…',
                onTap: _showGoto,
              ),
              const SizedBox(width: 10),
              _SmallButton(
                icon: Icons.last_page_rounded,
                label: 'Final',
                onTap: _st.isLast ? null : () => _command('last'),
              ),
            ],
          ),
        ),
        Padding(
          padding: const EdgeInsets.fromLTRB(20, 12, 20, 20),
          child: SizedBox(
            height: 132,
            child: Row(
              children: [
                Expanded(
                  flex: 2,
                  child: _BigButton(
                    icon: Icons.arrow_back_rounded,
                    primary: false,
                    semantics: 'Diapositiva anterior',
                    onTap: _st.canPrev ? () => _command('prev') : null,
                  ),
                ),
                const SizedBox(width: 12),
                Expanded(
                  flex: 3,
                  child: _BigButton(
                    icon: Icons.arrow_forward_rounded,
                    primary: true,
                    semantics: 'Diapositiva siguiente',
                    onTap: _st.canNext ? () => _command('next') : null,
                  ),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _Dot extends StatelessWidget {
  final Color color;
  const _Dot({required this.color});
  @override
  Widget build(BuildContext context) => Container(
    width: 8,
    height: 8,
    decoration: BoxDecoration(color: color, shape: BoxShape.circle),
  );
}

class _NotesCard extends StatelessWidget {
  final String notes;
  const _NotesCard({required this.notes});

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                const Icon(
                  Icons.sticky_note_2_outlined,
                  size: 18,
                  color: kMuted,
                ),
                const SizedBox(width: 8),
                Text('Notas', style: t.labelLarge?.copyWith(color: kMuted)),
              ],
            ),
            const SizedBox(height: 10),
            Text(
              notes.trim().isEmpty
                  ? 'Sin notas en esta diapositiva'
                  : notes.trim(),
              style: notes.trim().isEmpty
                  ? t.bodyMedium?.copyWith(
                      color: kMuted,
                      fontStyle: FontStyle.italic,
                    )
                  : t.bodyLarge?.copyWith(height: 1.45),
            ),
          ],
        ),
      ),
    );
  }
}

class _BigButton extends StatelessWidget {
  final IconData icon;
  final bool primary;
  final String semantics;
  final VoidCallback? onTap;
  const _BigButton({
    required this.icon,
    required this.primary,
    required this.semantics,
    this.onTap,
  });

  @override
  Widget build(BuildContext context) {
    final enabled = onTap != null;
    final bg = primary ? kGold : kSurfaceHigh;
    final fg = primary ? Colors.black : Colors.white;
    return Semantics(
      button: true,
      label: semantics,
      child: Material(
        color: enabled ? bg : bg.withValues(alpha: 0.25),
        borderRadius: BorderRadius.circular(24),
        child: InkWell(
          borderRadius: BorderRadius.circular(24),
          onTap: onTap,
          child: Center(
            child: Icon(
              icon,
              size: 48,
              color: enabled ? fg : fg.withValues(alpha: 0.35),
            ),
          ),
        ),
      ),
    );
  }
}

class _SmallButton extends StatelessWidget {
  final IconData icon;
  final String label;
  final VoidCallback? onTap;
  const _SmallButton({required this.icon, required this.label, this.onTap});

  @override
  Widget build(BuildContext context) {
    return Expanded(
      child: SizedBox(
        height: 48,
        child: OutlinedButton.icon(
          onPressed: onTap,
          icon: Icon(icon, size: 20),
          label: Text(label),
          style: OutlinedButton.styleFrom(
            foregroundColor: Colors.white,
            side: const BorderSide(color: kSurfaceHigh),
            shape: RoundedRectangleBorder(
              borderRadius: BorderRadius.circular(14),
            ),
          ),
        ),
      ),
    );
  }
}

class _GotoSheet extends StatelessWidget {
  final int count;
  final int current;
  const _GotoSheet({required this.count, required this.current});

  @override
  Widget build(BuildContext context) {
    return SafeArea(
      child: ConstrainedBox(
        constraints: BoxConstraints(
          maxHeight: MediaQuery.of(context).size.height * 0.6,
        ),
        child: GridView.builder(
          shrinkWrap: true,
          padding: const EdgeInsets.fromLTRB(20, 0, 20, 20),
          gridDelegate: const SliverGridDelegateWithMaxCrossAxisExtent(
            maxCrossAxisExtent: 72,
            mainAxisSpacing: 10,
            crossAxisSpacing: 10,
          ),
          itemCount: count,
          itemBuilder: (ctx, i) {
            final sel = i == current;
            return Material(
              color: sel ? kGold : kSurfaceHigh,
              borderRadius: BorderRadius.circular(14),
              child: InkWell(
                borderRadius: BorderRadius.circular(14),
                onTap: () => Navigator.pop(ctx, i),
                child: Center(
                  child: Text(
                    '${i + 1}',
                    style: TextStyle(
                      fontSize: 18,
                      fontWeight: FontWeight.w600,
                      color: sel ? Colors.black : Colors.white,
                    ),
                  ),
                ),
              ),
            );
          },
        ),
      ),
    );
  }
}

class _OfflineView extends StatelessWidget {
  final bool connected;
  final bool loaded;
  const _OfflineView({required this.connected, required this.loaded});

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    if (!loaded) return const Center(child: CircularProgressIndicator());
    return Center(
      child: Padding(
        padding: const EdgeInsets.all(32),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(
              connected ? Icons.desktop_access_disabled : Icons.wifi_off,
              size: 56,
              color: kMuted,
            ),
            const SizedBox(height: 16),
            Text(
              connected
                  ? 'slides no está abierto en modo remoto'
                  : 'No hay conexión con el servidor',
              textAlign: TextAlign.center,
              style: t.titleMedium,
            ),
            const SizedBox(height: 8),
            Text(
              connected
                  ? 'Ábrelo en el ordenador con:\nslides --remote presentacion.md'
                  : 'Comprueba que slides-remote sigue corriendo y que el '
                        'móvil está en la misma red. Se reconecta solo.',
              textAlign: TextAlign.center,
              style: t.bodyMedium?.copyWith(color: kMuted, height: 1.4),
            ),
          ],
        ),
      ),
    );
  }
}

class _NoPresentationView extends StatelessWidget {
  final VoidCallback onPick;
  const _NoPresentationView({required this.onPick});

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    return Center(
      child: Padding(
        padding: const EdgeInsets.all(32),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const Icon(Icons.slideshow_outlined, size: 56, color: kMuted),
            const SizedBox(height: 16),
            Text(
              'No hay ninguna presentación abierta',
              textAlign: TextAlign.center,
              style: t.titleMedium,
            ),
            const SizedBox(height: 20),
            FilledButton.icon(
              onPressed: onPick,
              icon: const Icon(Icons.folder_open_rounded),
              label: const Text('Elegir presentación'),
            ),
          ],
        ),
      ),
    );
  }
}
