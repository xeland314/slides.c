import 'models.dart';

/// Contenido de una carpeta dentro de la lista plana de presentaciones.
class FolderView {
  final String dir; // '' = raíz
  final List<SubFolder> folders;
  final List<Presentation> files;
  const FolderView(this.dir, this.folders, this.files);
}

class SubFolder {
  final String path; // relativa a la raíz
  final String name;
  final int count; // presentaciones dentro (recursivo)
  const SubFolder(this.path, this.name, this.count);
}

/// Subcarpetas y archivos directos de [dir].
FolderView folderView(List<Presentation> items, String dir) {
  final prefix = dir.isEmpty ? '' : '$dir/';
  final counts = <String, int>{};
  final files = <Presentation>[];
  for (final p in items) {
    if (p.dir == dir) {
      files.add(p);
      continue;
    }
    if (!p.dir.startsWith(prefix)) continue;
    final rest = p.dir.substring(prefix.length);
    final first = rest.split('/').first;
    if (first.isEmpty) continue;
    counts['$prefix$first'] = (counts['$prefix$first'] ?? 0) + 1;
  }
  final folders =
      counts.entries
          .map((e) => SubFolder(e.key, e.key.split('/').last, e.value))
          .toList()
        ..sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
  files.sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
  return FolderView(dir, folders, files);
}

/// Búsqueda por nombre, título o ruta (sin distinguir mayúsculas ni tildes).
List<Presentation> searchPresentations(List<Presentation> items, String q) {
  final terms = fold(q).split(RegExp(r'\s+')).where((t) => t.isNotEmpty);
  if (terms.isEmpty) return items;
  return items.where((p) {
    final hay = fold('${p.path} ${p.title}');
    return terms.every(hay.contains);
  }).toList();
}

/// Minúsculas y sin tildes, para comparar texto escrito en el móvil.
String fold(String s) {
  const from = 'áàäâãéèëêíìïîóòöôõúùüûñç';
  const to = 'aaaaaeeeeiiiiooooouuuunc';
  final lower = s.toLowerCase();
  final b = StringBuffer();
  for (final r in lower.runes) {
    final ch = String.fromCharCode(r);
    final i = from.indexOf(ch);
    b.write(i >= 0 ? to[i] : ch);
  }
  return b.toString();
}

/// Migas de pan: 'a/b/c' → ['', 'a', 'a/b', 'a/b/c'].
List<String> breadcrumbs(String dir) {
  final out = <String>[''];
  if (dir.isEmpty) return out;
  var acc = '';
  for (final part in dir.split('/')) {
    acc = acc.isEmpty ? part : '$acc/$part';
    out.add(acc);
  }
  return out;
}
