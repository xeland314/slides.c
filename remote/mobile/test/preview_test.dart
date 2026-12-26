import 'dart:convert';
import 'dart:typed_data';

import 'package:c_slides_remote/api.dart';
import 'package:c_slides_remote/models.dart';
import 'package:c_slides_remote/preview.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:http/testing.dart';

// PNG transparente de 1x1
final _img = base64Decode(
  'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==',
);

void main() {
  test('rev viene del estado y es 0 con un slides antiguo', () {
    expect(SlidesStatus.fromJson({'running': true, 'rev': 9}).rev, 9);
    expect(SlidesStatus.fromJson({'running': true}).rev, 0);
  });

  test('la caché no repite descargas y olvida los fallos', () async {
    var calls = 0;
    var fail = false;
    final c = PreviewCache((s, r, _) async {
      calls++;
      if (fail) throw const ApiException(404, 'no');
      return Uint8List.fromList([s, r]);
    }, capacity: 2);
    await c.get(0, 1);
    await c.get(0, 1);
    expect(calls, 1);
    await c.get(0, 2); // otra versión: otra miniatura
    expect(calls, 2);
    fail = true;
    await expectLater(c.get(1, 2), throwsA(isA<ApiException>()));
    fail = false;
    expect(await c.get(1, 2), [1, 2]);
    expect(calls, 4);
  });

  test('preview envía el token y rechaza otra versión', () async {
    late http.Request sent;
    final api = RemoteApi(
      'http://h:1',
      token: 'tok',
      client: MockClient((r) async {
        sent = r;
        return http.Response.bytes([1, 2], 200, headers: {'x-slides-rev': '5'});
      }),
    );
    expect(await api.preview(3, 720, 5), [1, 2]);
    expect(sent.url.toString(), 'http://h:1/api/preview?slide=3&width=720');
    expect(sent.headers['Authorization'], 'Bearer tok');
    await api.preview(3, 720, 5, step: 1);
    expect(sent.url.query, 'slide=3&width=720&step=1');
    await expectLater(api.preview(3, 720, 6), throwsA(isA<ApiException>()));
  });

  testWidgets('muestra la miniatura, y Fin tras la última', (tester) async {
    final cache = PreviewCache((_, _, _) async => _img);
    Widget app(int? slide) => MaterialApp(
      home: SlidePreview(cache: cache, slide: slide, rev: 1, label: 'Ahora'),
    );
    await tester.pumpWidget(app(0));
    await tester.pump();
    expect(find.byType(Image), findsOneWidget);
    await tester.pumpWidget(app(null));
    await tester.pump();
    expect(find.byType(Image), findsNothing);
    expect(find.text('Fin'), findsOneWidget);
  });
}
