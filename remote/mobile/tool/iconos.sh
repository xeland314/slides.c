#!/bin/sh
# Genera los iconos y la pantalla de arranque de la app a partir del logo del
# proyecto (../../logo.png). Requiere ImageMagick 7. Uso: tool/iconos.sh
set -eu
cd "$(dirname "$0")/.."

LOGO=../../logo.png
FONDO='#F9E6C6' # el crema del logo; igual que ic_launcher_background en colors.xml
RES=android/app/src/main/res
IOS=ios/Runner/Assets.xcassets

# redondeado <lado> <destino>: el logo con esquinas redondeadas y transparentes
redondeado() {
    r=$(($1 * 22 / 100))
    magick "$LOGO" -filter box -resize "$1x$1" \
        \( -size "$1x$1" xc:black -fill white \
           -draw "roundrectangle 0,0 $(($1 - 1)),$(($1 - 1)) $r,$r" \) \
        -alpha off -compose CopyOpacity -composite -strip "PNG32:$2"
}

# Logo dentro de la app
magick "$LOGO" -strip assets/logo.png

# Android. densidad:escala en cuartos de dp (mdpi = 4/4)
for d in mdpi:4 hdpi:6 xhdpi:8 xxhdpi:12 xxxhdpi:16; do
    dir=$RES/mipmap-${d%:*}
    e=${d#*:}
    mkdir -p "$dir" "$RES/drawable-${d%:*}"
    redondeado $((48 * e / 4)) "$dir/ic_launcher.png"
    # Icono adaptativo: lienzo de 108 dp con el dibujo en los 72 dp visibles,
    # subido 2 dp porque en el logo el gato queda algo por debajo del centro
    lado=$((108 * e / 4))
    magick -size "${lado}x${lado}" "xc:$FONDO" \
        \( "$LOGO" -filter box -resize "$((72 * e / 4))x" \) \
        -gravity center -geometry "+0-$((2 * e / 4))" -composite \
        -alpha off -strip "PNG24:$dir/ic_launcher_foreground.png"
    redondeado $((120 * e / 4)) "$RES/drawable-${d%:*}/launch_logo.png"
done

# iOS: sin transparencia (la App Store la rechaza); el sistema redondea
for f in "$IOS"/AppIcon.appiconset/Icon-App-*.png; do
    n=${f##*Icon-App-}                       # 83.5x83.5@2x.png
    pt=${n%%x*}
    x=${n##*@}; x=${x%x.png}
    px=$(awk "BEGIN { print $pt * $x }")
    magick "$LOGO" -filter box -resize "${px}x${px}" -alpha off -strip "PNG24:$f"
done
redondeado 120 "$IOS/LaunchImage.imageset/LaunchImage.png"
redondeado 240 "$IOS/LaunchImage.imageset/LaunchImage@2x.png"
redondeado 360 "$IOS/LaunchImage.imageset/LaunchImage@3x.png"
