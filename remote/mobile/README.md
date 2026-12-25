# C-Slides Remote (app móvil)

App Flutter para controlar C-Slides desde el móvil. Instrucciones completas,
arquitectura y API en [`../README.md`](../README.md).

```bash
flutter pub get
flutter run                  # dispositivo conectado
flutter build apk --release
flutter test
```

## Icono y pantalla de arranque

Salen del logo del proyecto (`logo.png`, en la raíz del repositorio). Si cambia, regenera todos
los tamaños de Android e iOS y `assets/logo.png` (requiere ImageMagick 7):

```bash
tool/iconos.sh
```
