/// Estado de slides.c tal como lo expone el servidor (rutas relativas a la
/// carpeta abierta).
class SlidesStatus {
  final bool running;
  final String root;
  final String mode;
  final String file;
  final String name;
  final int slide;
  final int count;

  /// `<!-- pause -->` ya pasadas en la diapositiva actual, y en total.
  final int step;
  final int steps;

  /// Cambia con el aspecto de la presentación: invalida las miniaturas. 0 si
  /// slides es una versión sin miniaturas.
  final int rev;
  final String title;
  final String notes;
  final List<String> tabs;

  const SlidesStatus({
    required this.running,
    this.root = '',
    this.mode = '',
    this.file = '',
    this.name = '',
    this.slide = 0,
    this.count = 0,
    this.step = 0,
    this.steps = 0,
    this.rev = 0,
    this.title = '',
    this.notes = '',
    this.tabs = const [],
  });

  static const offline = SlidesStatus(running: false);

  bool get hasPresentation => running && file.isNotEmpty && count > 0;
  bool get isFirst => slide <= 0;
  bool get isLast => slide >= count - 1;
  bool get canPrev => !isFirst || step > 0;
  bool get canNext => !isLast || step < steps;

  /// Parte [n] para pedir su miniatura; null si ya es la diapositiva completa.
  int? part(int n) => n < steps ? n : null;

  /// Estado previsto tras una orden, para no esperar al servidor; null si no
  /// cambia nada. Lo que no se sabe (título, notas, partes) llega después.
  SlidesStatus? after(String action, {int? slide}) {
    final inside =
        action == 'next' && step < steps || action == 'prev' && step > 0;
    final target = inside
        ? this.slide
        : switch (action) {
            'next' => this.slide + 1,
            'prev' => this.slide - 1,
            'first' => 0,
            'last' => count - 1,
            _ => slide ?? this.slide,
          }.clamp(0, count - 1);
    final same = target == this.slide;
    // Sin moverse, solo first y goto cambian algo: vuelven a la primera parte
    final rewinds = (action == 'first' || action == 'goto') && step > 0;
    if (same && !inside && !rewinds) return null;
    return SlidesStatus(
      running: true,
      root: root,
      mode: 'presenter',
      file: file,
      name: name,
      slide: target,
      count: count,
      step: inside ? step + (action == 'next' ? 1 : -1) : 0,
      steps: same ? steps : 0,
      rev: rev,
      title: same ? title : '',
      notes: same ? notes : '',
      tabs: tabs,
    );
  }

  factory SlidesStatus.fromJson(Map<String, dynamic> j) => SlidesStatus(
    running: j['running'] as bool? ?? false,
    root: j['root'] as String? ?? '',
    mode: j['mode'] as String? ?? '',
    file: j['file'] as String? ?? '',
    name: j['name'] as String? ?? '',
    slide: (j['slide'] as num?)?.toInt() ?? 0,
    count: (j['count'] as num?)?.toInt() ?? 0,
    step: (j['step'] as num?)?.toInt() ?? 0,
    steps: (j['steps'] as num?)?.toInt() ?? 0,
    rev: (j['rev'] as num?)?.toInt() ?? 0,
    title: j['title'] as String? ?? '',
    notes: j['notes'] as String? ?? '',
    tabs: (j['tabs'] as List?)?.cast<String>() ?? const [],
  );
}

class Presentation {
  final String path; // relativa a la raíz, con '/'
  final String dir; // carpeta relativa ('' = raíz)
  final String name;
  final String title;
  final int mtime;

  const Presentation({
    required this.path,
    required this.dir,
    required this.name,
    required this.title,
    required this.mtime,
  });

  factory Presentation.fromJson(Map<String, dynamic> j) => Presentation(
    path: j['path'] as String,
    dir: j['dir'] as String? ?? '',
    name: j['name'] as String? ?? '',
    title: j['title'] as String? ?? '',
    mtime: (j['mtime'] as num?)?.toInt() ?? 0,
  );
}

class PresentationList {
  final String root;
  final List<Presentation> items;
  const PresentationList(this.root, this.items);
}

class RecentItem {
  final String path;
  final DateTime openedAt;
  const RecentItem(this.path, this.openedAt);

  factory RecentItem.fromJson(Map<String, dynamic> j) => RecentItem(
    j['path'] as String,
    DateTime.fromMillisecondsSinceEpoch(
      ((j['opened_at'] as num?)?.toInt() ?? 0) * 1000,
    ),
  );
}

/// Servidor encontrado en la red local.
class DiscoveredServer {
  final String name;
  final String host;
  final int port;
  const DiscoveredServer(this.name, this.host, this.port);

  String get url => 'http://$host:$port';

  @override
  bool operator ==(Object other) =>
      other is DiscoveredServer && other.host == host && other.port == port;

  @override
  int get hashCode => Object.hash(host, port);
}
