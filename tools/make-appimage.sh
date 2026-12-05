#!/usr/bin/env bash
# Empacota o build Linux como AppImage ("pega em qualquer Linux").
# Uso:
#   ./tools/make-appimage.sh [nome-do-arquivo-de-saida]
# Saida padrao: ASH45-linux-x86_64.AppImage (na raiz do projeto)
# Precisa de: ./build.sh ja rodado (o binario em build/ASH45_artefacts/Release).
# linuxdeploy + appimagetool sao baixados sozinhos na primeira vez para
# .appimage-tools/ e reutilizados depois. Sem FUSE (containers/VMs) eles
# rodam via --appimage-extract — o script cuida disso sozinho.
# O binario real se chama "ASH Studio 45 Native" (com espacos); o AppImage
# expoe o lancador `ash45`, que chama o binario real (ver packaging/).
set -euo pipefail
cd "$(dirname "$0")/.."

EXE="build/ASH45_artefacts/Release/ASH Studio 45 Native"
[ -x "$EXE" ] || { echo "Build nao encontrado: rode ./build.sh primeiro" >&2; exit 1; }
OUT="${1:-ASH45-linux-x86_64.AppImage}"
TOOLS_DIR="${APPIMAGE_TOOLS_DIR:-$PWD/.appimage-tools}"
mkdir -p "$TOOLS_DIR"

LINUXDEPLOY="$TOOLS_DIR/linuxdeploy-x86_64.AppImage"
APPIMAGETOOL="$TOOLS_DIR/appimagetool-x86_64.AppImage"
if [ ! -f "$LINUXDEPLOY" ]; then
  echo "Baixando linuxdeploy..."
  curl -sSL -o "$LINUXDEPLOY" https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
fi
if [ ! -f "$APPIMAGETOOL" ]; then
  echo "Baixando appimagetool..."
  curl -sSL -o "$APPIMAGETOOL" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
fi
chmod +x "$LINUXDEPLOY" "$APPIMAGETOOL"

# Roda um AppImage mesmo sem FUSE: extrai uma vez e usa o AppRun extraido.
# (Nao da para testar com --appimage-version: o runtime responde a essa
# opcao sem montar o AppImage, entao ela "funciona" mesmo sem FUSE. O teste
# confiavel e a existencia de /dev/fuse.)
run_img() {
  local img="$1"; shift
  if [ -e /dev/fuse ]; then
    "$img" "$@"
  else
    local base dir
    base="$(basename "$img" .AppImage)"
    dir="$TOOLS_DIR/$base.extracted"
    if [ ! -x "$dir/squashfs-root/AppRun" ]; then
      echo "Sem FUSE (/dev/fuse nao existe): extraindo $(basename "$img")..."
      rm -rf "$dir"
      mkdir -p "$dir"
      (cd "$dir" && "$img" --appimage-extract >/dev/null 2>&1)
      [ -x "$dir/squashfs-root/AppRun" ] || { echo "Falha ao extrair $img" >&2; return 1; }
    fi
    "$dir/squashfs-root/AppRun" "$@"
  fi
}

# Lancador `ash45` (o binario real tem espacos no nome; o .desktop chama ash45).
# O linuxdeploy cria AppRun como symlink para este arquivo, entao o caminho
# precisa ser resolvido com readlink -f (senao dirname($0) aponta para a
# raiz do AppDir e o binario nao e achado). O LD_LIBRARY_PATH inclui o
# usr/lib do pacote para as bibliotecas embutidas (brotli/bz2/png).
rm -rf AppDir
mkdir -p AppDir/usr/bin
cat > AppDir/usr/bin/ash45 <<'EOF'
#!/bin/sh
# Lancador dentro do AppImage: o binario real se chama "ASH Studio 45 Native".
SELF="$(readlink -f "$0")"
DIR="$(dirname "$SELF")"
export LD_LIBRARY_PATH="$DIR/../lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$DIR/ASH Studio 45 Native" "$@"
EOF
chmod +x AppDir/usr/bin/ash45

echo "Empacotando bibliotecas com linuxdeploy..."
run_img "$LINUXDEPLOY" --appdir AppDir \
  --executable "$EXE" \
  --desktop-file packaging/ash45.desktop \
  --icon-file packaging/ash45.png

# Avisos LGPL do SoundTouch e do Shine: precisam acompanhar a distribuicao.
mkdir -p AppDir/usr/share/doc/ash45
cp build/_deps/soundtouch-src/COPYING.TXT AppDir/usr/share/doc/ash45/COPYING.SoundTouch.txt
cp build/_deps/shine-src/COPYING AppDir/usr/share/doc/ash45/COPYING.Shine.txt
# O AppImage sera usado por outros usuarios: tudo precisa ser legivel por
# todos (nesta maquina o umask cria arquivos 660/770, que o appimagetool
# rejeita).
chmod -R a+rX AppDir

echo "Gerando $OUT..."
rm -f "$OUT"
run_img "$APPIMAGETOOL" AppDir "$OUT"
chmod +x "$OUT"
ls -lh "$OUT"
echo
echo "Pronto: ./$OUT"
echo "Testar: ./$OUT  (ou, sem FUSE: ./$OUT --appimage-extract-and-run)"
