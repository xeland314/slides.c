import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'screens/connect_screen.dart';
import 'screens/remote_screen.dart';
import 'session.dart';

// Paleta tomada del presentador: fondo casi negro y el dorado de la vista
// general (Tab) para lo seleccionado.
const kBg = Color(0xFF0F0F14);
const kSurface = Color(0xFF1A1A22);
const kSurfaceHigh = Color(0xFF24242E);
const kGold = Color(0xFFFFD600);
const kMuted = Color(0xFF8C8C99);

void main() async {
  WidgetsFlutterBinding.ensureInitialized();
  SystemChrome.setSystemUIOverlayStyle(SystemUiOverlayStyle.light);
  final session = await Session.load();
  runApp(SlidesRemoteApp(initial: session));
}

ThemeData buildTheme() {
  final scheme =
      ColorScheme.fromSeed(
        seedColor: kGold,
        brightness: Brightness.dark,
      ).copyWith(
        primary: kGold,
        onPrimary: Colors.black,
        surface: kBg,
        surfaceContainerLow: kSurface,
        surfaceContainer: kSurface,
        surfaceContainerHigh: kSurfaceHigh,
        onSurfaceVariant: kMuted,
      );
  return ThemeData(
    colorScheme: scheme,
    scaffoldBackgroundColor: kBg,
    useMaterial3: true,
    appBarTheme: const AppBarTheme(
      backgroundColor: kBg,
      surfaceTintColor: Colors.transparent,
      centerTitle: false,
    ),
    cardTheme: CardThemeData(
      color: kSurface,
      elevation: 0,
      margin: EdgeInsets.zero,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
    ),
    inputDecorationTheme: InputDecorationTheme(
      filled: true,
      fillColor: kSurface,
      border: OutlineInputBorder(
        borderRadius: BorderRadius.circular(12),
        borderSide: BorderSide.none,
      ),
    ),
    snackBarTheme: const SnackBarThemeData(behavior: SnackBarBehavior.floating),
  );
}

class SlidesRemoteApp extends StatelessWidget {
  final Session? initial;
  const SlidesRemoteApp({super.key, this.initial});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'C-Slides Remote',
      debugShowCheckedModeBanner: false,
      theme: buildTheme(),
      home: initial == null
          ? const ConnectScreen()
          : RemoteScreen(session: initial!),
    );
  }
}
