import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../api.dart';
import '../browse.dart';
import '../main.dart';
import '../models.dart';

/// Presentaciones de la carpeta abierta en slides y sus subcarpetas.
/// Devuelve (pop) el estado nuevo tras abrir una.
class PresentationsScreen extends StatefulWidget {
  final RemoteApi api;
  final SlidesStatus current;
  const PresentationsScreen({
    super.key,
    required this.api,
    required this.current,
  });

  @override
  State<PresentationsScreen> createState() => _PresentationsScreenState();
}

class _PresentationsScreenState extends State<PresentationsScreen> {
  final _search = TextEditingController();
  List<Presentation> _items = [];
  List<RecentItem> _recent = [];
  String _root = '';
  String _dir = '';
  bool _loading = true;
  String? _error;
  String? _opening; // ruta que se está abriendo

  @override
  void initState() {
    super.initState();
    _root = widget.current.root;
    // Empieza en la carpeta de la presentación actual
    final f = widget.current.file;
    _dir = f.contains('/') ? f.substring(0, f.lastIndexOf('/')) : '';
    _load();
  }

  @override
  void dispose() {
    _search.dispose();
    super.dispose();
  }

  Future<void> _load({bool refresh = false}) async {
    setState(() {
      _loading = !refresh;
      _error = null;
    });
    try {
      final list = await widget.api.presentations(refresh: refresh);
      List<RecentItem> recent = [];
      try {
        recent = await widget.api.recent();
      } catch (_) {}
      if (!mounted) return;
      setState(() {
        _items = list.items;
        _root = list.root;
        _recent = recent;
        // La carpeta pudo desaparecer
        if (_dir.isNotEmpty &&
            !_items.any((p) => p.dir == _dir || p.dir.startsWith('$_dir/'))) {
          _dir = '';
        }
      });
    } on ApiException catch (e) {
      if (mounted) setState(() => _error = e.message);
    } finally {
      if (mounted) setState(() => _loading = false);
    }
  }

  Future<void> _open(String path) async {
    if (_opening != null) return;
    if (path == widget.current.file) {
      Navigator.pop(context);
      return;
    }
    HapticFeedback.selectionClick();
    setState(() => _opening = path);
    try {
      final st = await widget.api.open(path);
      if (mounted) Navigator.pop(context, st);
    } on ApiException catch (e) {
      if (!mounted) return;
      setState(() => _opening = null);
      ScaffoldMessenger.of(context)
          .showSnackBar(SnackBar(content: Text(e.message)));
    }
  }

  bool get _searching => _search.text.trim().isNotEmpty;

  Future<bool> _onBack() async {
    if (_searching) {
      setState(() => _search.clear());
      return false;
    }
    if (_dir.isNotEmpty) {
      final i = _dir.lastIndexOf('/');
      setState(() => _dir = i < 0 ? '' : _dir.substring(0, i));
      return false;
    }
    return true;
  }

  @override
  Widget build(BuildContext context) {
    return PopScope(
      canPop: !_searching && _dir.isEmpty,
      onPopInvokedWithResult: (didPop, _) {
        if (!didPop) _onBack();
      },
      child: Scaffold(
        appBar: AppBar(
          title: const Text('Presentaciones'),
          bottom: PreferredSize(
            preferredSize: const Size.fromHeight(64),
            child: Padding(
              padding: const EdgeInsets.fromLTRB(16, 0, 16, 12),
              child: TextField(
                controller: _search,
                onChanged: (_) => setState(() {}),
                textInputAction: TextInputAction.search,
                decoration: InputDecoration(
                  hintText: 'Buscar en $_root',
                  prefixIcon: const Icon(Icons.search),
                  isDense: true,
                  suffixIcon: _searching
                      ? IconButton(
                          icon: const Icon(Icons.close),
                          onPressed: () => setState(() => _search.clear()),
                        )
                      : null,
                ),
              ),
            ),
          ),
        ),
        body: _buildBody(),
      ),
    );
  }

  Widget _buildBody() {
    if (_loading) return const Center(child: CircularProgressIndicator());
    if (_error != null) {
      return Center(
        child: Padding(
          padding: const EdgeInsets.all(32),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              Text(_error!, textAlign: TextAlign.center),
              const SizedBox(height: 16),
              FilledButton(onPressed: _load, child: const Text('Reintentar')),
            ],
          ),
        ),
      );
    }
    return RefreshIndicator(
      onRefresh: () => _load(refresh: true),
      child: _searching ? _buildSearch() : _buildFolder(),
    );
  }

  Widget _buildSearch() {
    final res = searchPresentations(_items, _search.text);
    if (res.isEmpty) {
      return ListView(
        children: const [
          SizedBox(height: 80),
          Center(
            child: Text('Sin resultados', style: TextStyle(color: kMuted)),
          ),
        ],
      );
    }
    return ListView.builder(
      physics: const AlwaysScrollableScrollPhysics(),
      itemCount: res.length,
      itemBuilder: (_, i) => _fileTile(res[i], showDir: true),
    );
  }

  Widget _buildFolder() {
    final view = folderView(_items, _dir);
    final byPath = {for (final p in _items) p.path: p};
    final recent = _dir.isEmpty
        ? _recent.where((r) => byPath.containsKey(r.path)).take(3).toList()
        : <RecentItem>[];
    final t = Theme.of(context).textTheme;

    return ListView(
      physics: const AlwaysScrollableScrollPhysics(),
      padding: const EdgeInsets.only(bottom: 24),
      children: [
        _Breadcrumbs(
          root: _root,
          dir: _dir,
          onTap: (d) => setState(() => _dir = d),
        ),
        if (recent.isNotEmpty) ...[
          _header('Recientes', t),
          for (final r in recent) _fileTile(byPath[r.path]!, showDir: true),
          _header(_dir.isEmpty ? 'Carpeta' : _dir.split('/').last, t),
        ],
        for (final f in view.folders)
          ListTile(
            leading: const Icon(Icons.folder_rounded, color: kGold),
            title: Text(f.name),
            subtitle: Text(
              '${f.count} presentaci${f.count == 1 ? 'ón' : 'ones'}',
              style: const TextStyle(color: kMuted),
            ),
            trailing: const Icon(Icons.chevron_right),
            onTap: () => setState(() => _dir = f.path),
          ),
        for (final p in view.files) _fileTile(p),
        if (view.folders.isEmpty && view.files.isEmpty)
          const Padding(
            padding: EdgeInsets.all(40),
            child: Center(
              child: Text(
                'No hay archivos .md en esta carpeta',
                style: TextStyle(color: kMuted),
              ),
            ),
          ),
      ],
    );
  }

  Widget _header(String text, TextTheme t) => Padding(
    padding: const EdgeInsets.fromLTRB(16, 16, 16, 4),
    child: Text(
      text.toUpperCase(),
      style: t.labelSmall?.copyWith(color: kMuted, letterSpacing: 1.2),
    ),
  );

  Widget _fileTile(Presentation p, {bool showDir = false}) {
    final isCurrent = p.path == widget.current.file;
    final isOpen = widget.current.tabs.contains(p.path);
    final title = p.title.isNotEmpty ? p.title : p.name;
    final sub = [if (showDir && p.dir.isNotEmpty) '${p.dir}/', p.name].join();
    return ListTile(
      leading: Icon(
        isCurrent ? Icons.slideshow_rounded : Icons.description_outlined,
        color: isCurrent ? kGold : null,
      ),
      title: Text(
        title,
        maxLines: 2,
        overflow: TextOverflow.ellipsis,
        style: TextStyle(
          fontWeight: isCurrent ? FontWeight.w600 : FontWeight.normal,
        ),
      ),
      subtitle: Text(
        sub,
        maxLines: 1,
        overflow: TextOverflow.ellipsis,
        style: const TextStyle(color: kMuted),
      ),
      trailing: _opening == p.path
          ? const SizedBox(
              width: 20,
              height: 20,
              child: CircularProgressIndicator(strokeWidth: 2),
            )
          : isCurrent
          ? const _Badge('En pantalla', kGold)
          : isOpen
          ? const _Badge('Abierta', kMuted)
          : null,
      onTap: () => _open(p.path),
    );
  }
}

class _Badge extends StatelessWidget {
  final String text;
  final Color color;
  const _Badge(this.text, this.color);

  @override
  Widget build(BuildContext context) => Container(
    padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 3),
    decoration: BoxDecoration(
      border: Border.all(color: color),
      borderRadius: BorderRadius.circular(20),
    ),
    child: Text(text, style: TextStyle(color: color, fontSize: 11)),
  );
}

class _Breadcrumbs extends StatelessWidget {
  final String root;
  final String dir;
  final ValueChanged<String> onTap;
  const _Breadcrumbs({
    required this.root,
    required this.dir,
    required this.onTap,
  });

  @override
  Widget build(BuildContext context) {
    final crumbs = breadcrumbs(dir);
    // reverse: la carpeta actual siempre visible; minWidth: si cabe, a la izquierda
    return LayoutBuilder(
      builder: (context, box) => SingleChildScrollView(
        scrollDirection: Axis.horizontal,
        reverse: true,
        padding: const EdgeInsets.symmetric(horizontal: 8),
        child: ConstrainedBox(
          constraints: BoxConstraints(minWidth: box.maxWidth - 16),
          child: Row(
            children: [
              for (var i = 0; i < crumbs.length; i++) ...[
                if (i > 0)
                  const Icon(Icons.chevron_right, size: 18, color: kMuted),
                TextButton(
                  onPressed: i == crumbs.length - 1
                      ? null
                      : () => onTap(crumbs[i]),
                  style: TextButton.styleFrom(
                    disabledForegroundColor: Colors.white,
                    foregroundColor: kMuted,
                    padding: const EdgeInsets.symmetric(horizontal: 8),
                    minimumSize: const Size(0, 36),
                  ),
                  child: i == 0
                      ? Row(
                          mainAxisSize: MainAxisSize.min,
                          children: [
                            const Icon(Icons.home_rounded, size: 18),
                            const SizedBox(width: 4),
                            Text(root),
                          ],
                        )
                      : Text(crumbs[i].split('/').last),
                ),
              ],
            ],
          ),
        ),
      ),
    );
  }
}
