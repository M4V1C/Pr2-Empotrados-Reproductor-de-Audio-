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
rm -rf "$B"; mkdir -p "$B/overlay/usr/bin"
cp "$HERE/de1soc/genimage.cfg" "$HERE/de1soc/uboot.fragment" "$B/"
cp -r "$HERE/de1soc/overlay/." "$B/overlay/"
cp "$HERE/de1soc/pr2_de1soc_defconfig" "$BR_DIR/configs/"
# extlinux.conf va a la particion FAT (genimage la toma de output/images)
mkdir -p "$BR_DIR/output/images/extlinux"
cp "$HERE/de1soc/boot/extlinux.conf" "$BR_DIR/output/images/extlinux/"
# configuracion de la FPGA para U-Boot (T2.10): el .rbf comprimido que genera quartus_cpf
RBF=$REPO/hw/quartus/output_files/soc_system.rbf
if [ ! -f "$RBF" ]; then
    echo "ERROR: falta $RBF. En PowerShell, dentro de hw\quartus:" >&2
    echo "  quartus_cpf -c -o bitstream_compression=on output_files\de1_soc.sof output_files\soc_system.rbf" >&2
    exit 1
fi
cp "$RBF" "$BR_DIR/output/images/soc_system.rbf"
# carpeta de canciones en la particion FAT (los WAV se copian desde Windows)
mkdir -p "$BR_DIR/output/images/musica"
cat > "$BR_DIR/output/images/musica/LEEME.txt" <<'TXT'
Copie aqui las canciones: archivos .wav PCM de 16 bits, mono o estereo, a 8000, 16000 o
44100 Hz. El titulo, artista y album salen de las etiquetas LIST/INFO del WAV (INAM, IART,
IPRD); si no las tiene, del nombre "Artista - Titulo.wav".
TXT

cd "$BR_DIR"
make pr2_de1soc_defconfig
# Si U-Boot ya estaba compilado, aplicar de nuevo la configuracion (fragmento incluido).
if [ -d output/build/uboot-2024.07 ]; then make uboot-reconfigure; fi
make -j"$(nproc)" 2>&1 | tee "$WORK/build.log"

# Programa del HPS (sw/hps + sw/storage) con el compilador cruzado que Buildroot acaba de
# instalar; va al overlay (/usr/bin/reproductor) y un segundo 'make' rearma la imagen (rapido:
# solo vuelve a empaquetar el rootfs y la SD).
# Buildroot siempre crea el alias arm-linux-gcc (envoltorio del toolchain de Bootlin, con las
# opciones de la arquitectura: cortex-a9, NEON, hard-float).
CC=$BR_DIR/output/host/bin/arm-linux-gcc
if [ ! -x "$CC" ]; then
    echo "ERROR: no existe $CC; compiladores disponibles:" >&2
    ls "$BR_DIR/output/host/bin" | grep -- '-gcc$' >&2 || true
    exit 1
fi
echo ">> Compilando el reproductor del HPS con $(basename "$CC")"
SW=$REPO/sw
"$CC" -std=c11 -O2 -Wall -Wextra -o "$B/overlay/usr/bin/reproductor" \
    "$SW/hps/main_reproductor.c" "$SW/hps/player.c" "$SW/hps/shm_hps.c" "$SW/hps/shm_sink.c" \
    "$SW/storage/playlist.c" "$SW/storage/track_reader.c" "$SW/storage/wav_meta.c"
make 2>&1 | tee -a "$WORK/build.log"

mkdir -p "$REPO/build"
cp output/images/sdcard.img "$REPO/build/sdcard_de1soc.img"
echo ">> Listo: $REPO/build/sdcard_de1soc.img"
ls -lh output/images
