import 'package:c_slides_remote/screens/connect_screen.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:shared_preferences/shared_preferences.dart';

void main() {
  testWidgets('la pantalla de conexión muestra el logo', (tester) async {
    SharedPreferences.setMockInitialValues({});
    await tester.pumpWidget(const MaterialApp(home: ConnectScreen()));
    expect(
      find.byWidgetPredicate(
        (w) =>
            w is Image &&
            w.image is AssetImage &&
            (w.image as AssetImage).assetName == 'assets/logo.png',
      ),
      findsOneWidget,
    );
    await tester.pumpWidget(const SizedBox()); // cancela la búsqueda en red
    await tester.pump(const Duration(seconds: 30));
  });

  test('el logo está empaquetado como asset', () async {
    TestWidgetsFlutterBinding.ensureInitialized();
    final data = await rootBundle.load('assets/logo.png');
    expect(data.lengthInBytes, greaterThan(0));
  });
}
