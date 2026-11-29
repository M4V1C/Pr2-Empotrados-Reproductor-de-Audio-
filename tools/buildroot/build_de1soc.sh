#!/usr/bin/env bash
# =====================================================================
# Construye la imagen de la microSD para la DE1-SoC con Buildroot.
# Correr en Ubuntu (WSL):  /mnt/c/Pr2-Empotrados-Reproductor-de-Audio-/tools/buildroot/build_de1soc.sh
#
# Buildroot se instala en ~/pr2-br (disco de Linux): compilar en /mnt/c es
# muy lento y Buildroot no tolera bien el sistema de archivos de Windows.
# Al final copia sdcard.img a <repo>/build/sdcard_de1soc.img.
# =====================================================================
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
BR_VER=${BR_VER:-2025.02}
WORK=${WORK:-$HOME/pr2-br}
BR_DIR=$WORK/buildroot-$BR_VER

# WSL agrega al PATH las carpetas de Windows (con espacios): Buildroot se niega
# a compilar con eso. Se usa un PATH solo de Linux.
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

for c in make gcc g++ wget cpio unzip rsync bc file patch perl python3; do
    command -v "$c" >/dev/null || { echo "Falta '$c'. Ver los paquetes en docs/hps-linux.md" >&2; exit 1; }
done

mkdir -p "$WORK"
if [ ! -d "$BR_DIR" ]; then
    echo ">> Descargando Buildroot $BR_VER"
    wget -O "$WORK/br.tar.gz" "https://buildroot.org/downloads/buildroot-$BR_VER.tar.gz"
    mkdir -p "$BR_DIR"
    tar -xzf "$WORK/br.tar.gz" --strip-components=1 -C "$BR_DIR"
    rm -f "$WORK/br.tar.gz"
fi

# Archivos de la placa dentro del arbol de Buildroot
B=$BR_DIR/board/pr2_de1soc
rm -rf "$B"; mkdir -p "$B/overlay"
cp "$HERE/de1soc/genimage.cfg" "$B/"
cp "$HERE/de1soc/pr2_de1soc_defconfig" "$BR_DIR/configs/"
# extlinux.conf va a la particion FAT (genimage la toma de output/images)
mkdir -p "$BR_DIR/output/images/extlinux"
cp "$HERE/de1soc/boot/extlinux.conf" "$BR_DIR/output/images/extlinux/"

cd "$BR_DIR"
make pr2_de1soc_defconfig
make -j"$(nproc)" 2>&1 | tee "$WORK/build.log"

mkdir -p "$REPO/build"
cp output/images/sdcard.img "$REPO/build/sdcard_de1soc.img"
echo ">> Listo: $REPO/build/sdcard_de1soc.img"
ls -lh output/images
