import 'package:c_slides_remote/api.dart';
import 'package:c_slides_remote/browse.dart';
import 'package:c_slides_remote/models.dart';
import 'package:flutter_test/flutter_test.dart';

Presentation p(String path, [String title = '']) {
  final i = path.lastIndexOf('/');
  return Presentation(
    path: path,
    dir: i < 0 ? '' : path.substring(0, i),
    name: i < 0 ? path : path.substring(i + 1),
    title: title,
    mtime: 0,
  );
}

void main() {
  final items = [
    p('intro.md', 'Introducción'),
    p('charlas/go.md', 'Go concurrente'),
    p('charlas/2025/c.md', 'Punteros en C'),
    p('charlas/2025/zig.md'),
    p('cursos/flutter/b.markdown', 'Widgets'),
  ];

  test('folderView en la raíz', () {
    final v = folderView(items, '');
    expect(v.files.map((f) => f.path), ['intro.md']);
    expect(v.folders.map((f) => '${f.name}:${f.count}'), [
      'charlas:3',
      'cursos:1',
    ]);
  });

  test('folderView en subcarpeta', () {
    final v = folderView(items, 'charlas');
    expect(v.files.map((f) => f.path), ['charlas/go.md']);
    expect(v.folders.map((f) => f.path), ['charlas/2025']);
  });

  test('una carpeta con prefijo parecido no se mezcla', () {
    final v = folderView([...items, p('charlas-viejas/x.md')], 'charlas');
    expect(v.folders.map((f) => f.path), ['charlas/2025']);
  });

  test('búsqueda sin tildes y por varias palabras', () {
    expect(searchPresentations(items, 'introduccion').map((e) => e.path), [
      'intro.md',
    ]);
    expect(searchPresentations(items, '2025 punteros').map((e) => e.path), [
      'charlas/2025/c.md',
    ]);
    expect(searchPresentations(items, '  ').length, items.length);
  });

  test('breadcrumbs', () {
    expect(breadcrumbs(''), ['']);
    expect(breadcrumbs('a/b'), ['', 'a', 'a/b']);
  });

  test('normalizeBaseUrl', () {
    expect(normalizeBaseUrl('192.168.1.5'), 'http://192.168.1.5:8765');
    expect(normalizeBaseUrl(' 192.168.1.5:9000 '), 'http://192.168.1.5:9000');
    expect(normalizeBaseUrl('http://pc.local:8765/'), 'http://pc.local:8765');
    // Túnel / proxy: con esquema y sin puerto se usa el del esquema
    expect(
      normalizeBaseUrl('https://abc-def.trycloudflare.com'),
      'https://abc-def.trycloudflare.com',
    );
    expect(
      normalizeBaseUrl('https://slides.example.com/'),
      'https://slides.example.com',
    );
    expect(normalizeBaseUrl('http://'), '');
  });

  test('SlidesStatus.fromJson', () {
    final s = SlidesStatus.fromJson({
      'running': true,
      'file': 'a.md',
      'slide': 2,
      'count': 3,
      'tabs': ['a.md'],
    });
    expect(s.hasPresentation, isTrue);
    expect(s.isLast, isTrue);
    expect(SlidesStatus.offline.hasPresentation, isFalse);
  });
}
