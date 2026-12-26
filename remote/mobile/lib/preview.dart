import 'dart:async';
import 'dart:typed_data';

import 'package:flutter/material.dart';

import 'main.dart';

typedef PreviewLoader = Future<Uint8List> Function(
  int slide,
  int rev,
  int? step,
);

/// Miniaturas ya descargadas, por diapositiva, versión (`rev`) y parte. Guarda las
/// últimas [capacity] y no repite una descarga en curso.
class PreviewCache {
  final PreviewLoader _load;
  final int capacity;
  final _items = <(int, int, int?), Future<Uint8List>>{}; // en orden de uso

  PreviewCache(this._load, {this.capacity = 24});

  Future<Uint8List> get(int slide, int rev, [int? step]) {
    final key = (slide, rev, step);
    final hit = _items.remove(key);
    if (hit != null) return _items[key] = hit; // pasa a ser la más reciente
    final f = _load(slide, rev, step);
    _items[key] = f;
    // Un fallo no se guarda: se reintenta la próxima vez que haga falta
    f.then<void>(
      (_) {},
      onError: (_) {
        if (identical(_items[key], f)) _items.remove(key);
      },
    );
    if (_items.length > capacity) _items.remove(_items.keys.first);
    return f;
  }
}

/// Miniatura de una diapositiva. Mientras llega la nueva deja la anterior, para
/// que no parpadee al avanzar. [slide] null = no hay más diapositivas.
class SlidePreview extends StatefulWidget {
  final PreviewCache cache;
  final int? slide;

  /// Pausas ya pasadas; null = diapositiva completa.
  final int? step;
  final int rev;
  final String label;
  final bool active;
  const SlidePreview({
    super.key,
    required this.cache,
    required this.slide,
    this.step,
    required this.rev,
    required this.label,
    this.active = false,
  });

  @override
  State<SlidePreview> createState() => _SlidePreviewState();
}

class _SlidePreviewState extends State<SlidePreview> {
  Uint8List? _bytes;
  bool _failed = false;

  @override
  void initState() {
    super.initState();
    _fetch();
  }

  @override
  void didUpdateWidget(SlidePreview old) {
    super.didUpdateWidget(old);
    if (old.slide != widget.slide ||
        old.rev != widget.rev ||
        old.step != widget.step) {
      _fetch();
    }
  }

  Future<void> _fetch() async {
    final slide = widget.slide, rev = widget.rev, step = widget.step;
    if (slide == null) {
      _bytes = null;
      return;
    }
    bool stale() =>
        !mounted ||
        widget.slide != slide ||
        widget.rev != rev ||
        widget.step != step;
    try {
      final b = await widget.cache.get(slide, rev, step);
      if (stale()) return;
      setState(() {
        _bytes = b;
        _failed = false;
      });
    } catch (_) {
      if (stale()) return;
      setState(() {
        _bytes = null;
        _failed = true;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    final bytes = _bytes;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      mainAxisSize: MainAxisSize.min,
      children: [
        Text(widget.label, style: t.labelSmall?.copyWith(color: kMuted)),
        const SizedBox(height: 6),
        Container(
          foregroundDecoration: BoxDecoration(
            borderRadius: BorderRadius.circular(10),
            border: Border.all(
              color: widget.active ? kGold : kSurfaceHigh,
              width: widget.active ? 2 : 1,
            ),
          ),
          child: ClipRRect(
            borderRadius: BorderRadius.circular(10),
            child: bytes != null
                ? Image.memory(
                    bytes,
                    width: double.infinity,
                    fit: BoxFit.fitWidth,
                    gaplessPlayback: true,
                    semanticLabel: '${widget.label}: miniatura',
                  )
                : AspectRatio(
                    aspectRatio: 16 / 9,
                    child: ColoredBox(
                      color: kSurface,
                      child: Center(
                        child: widget.slide == null
                            ? Text(
                                'Fin',
                                style: t.bodyMedium?.copyWith(color: kMuted),
                              )
                            : _failed
                            ? const Icon(
                                Icons.image_not_supported_outlined,
                                color: kMuted,
                              )
                            : null,
                      ),
                    ),
                  ),
          ),
        ),
      ],
    );
  }
}
