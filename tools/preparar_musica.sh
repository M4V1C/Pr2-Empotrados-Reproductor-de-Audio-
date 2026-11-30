#!/usr/bin/env bash
# preparar_musica.sh — convierte canciones (mp3, flac, m4a, ogg, wav...) al
# formato que acepta el reproductor: WAV PCM 16 bits, 8/16/44,1 kHz, mono o
# estereo, con titulo/artista/album en el bloque LIST/INFO (INAM/IART/IPRD).
#
# Uso:  tools/preparar_musica.sh <carpeta_origen> <carpeta_destino>
#
# Las canciones se ordenan por nombre y se reparten asi (para cubrir las tres
# frecuencias del enunciado y los dos numeros de canales):
#   1-4  -> 44100 Hz estereo      5-7 -> 16000 Hz estereo
#   8-9  -> 8000 Hz mono          10+ -> 16000 Hz mono
# Se puede forzar una sola frecuencia para todas:  FS=44100 CANALES=2 tools/...
#
# Catalogo opcional: si <carpeta_origen>/canciones.csv existe, manda el. Una
# linea por cancion, separada por ';' (los titulos pueden llevar comas):
#   archivo;fs;canales;titulo;artista;album
# fs/canales vacios = reparto por defecto; titulo/artista/album vacios = se
# toman del archivo. Lineas que empiezan con '#' se ignoran. El orden de las
# lineas es el orden de reproduccion.
#
# Sin catalogo, las etiquetas salen del archivo de origen (ID3, Vorbis, MP4...).
# Si faltan, se usa el nombre "Artista - Titulo.ext" (acepta "_" como espacio);
# el album por defecto es ALBUM_DEF.
#
# Use solo ASCII o Latin-1 (tildes, enie) en las etiquetas: el VGA del Nios
# muestra '?' para otros alfabetos (chino, japones), asi que use romanizacion. El nombre de salida es "NN - Titulo.wav" en ASCII (sin tildes),
# porque el reproductor ordena por nombre y la FAT se monta con iso8859-1.
set -euo pipefail

ORIG=${1:?carpeta de origen}
DEST=${2:?carpeta de destino}
ALBUM_DEF=${ALBUM_DEF:-"Proyecto II CE-1113"}
LIMITE_MIB=${LIMITE_MIB:-480}   # la FAT de la imagen mide 512 MiB

command -v ffmpeg >/dev/null && command -v ffprobe >/dev/null ||
    { echo "Falta ffmpeg/ffprobe (sudo apt install ffmpeg)"; exit 1; }
mkdir -p "$DEST"

CSV="$ORIG/canciones.csv"
declare -A C_FS C_CH C_TIT C_ART C_ALB
if [ -f "$CSV" ]; then
    ARCH=()
    while IFS=';' read -r a fs ch t ar al || [ -n "$a" ]; do
        a=${a%$'\r'}; al=${al%$'\r'}          # el CSV puede venir de Windows
        [[ -z "$a" || "$a" == \#* || "$a" == archivo ]] && continue
        [ -f "$ORIG/$a" ] || { echo "ERROR: $a (en canciones.csv) no existe"; exit 1; }
        ARCH+=("$ORIG/$a")
        C_FS[$a]=$fs; C_CH[$a]=$ch; C_TIT[$a]=$t; C_ART[$a]=$ar; C_ALB[$a]=$al
    done < "$CSV"
    echo "Usando el catalogo $CSV (${#ARCH[@]} canciones)"
else
mapfile -d '' ARCH < <(find "$ORIG" -maxdepth 1 -type f \
    \( -iname '*.mp3' -o -iname '*.flac' -o -iname '*.m4a' -o -iname '*.ogg' \
       -o -iname '*.opus' -o -iname '*.wav' -o -iname '*.aac' \) -print0 | sort -z)
fi
[ ${#ARCH[@]} -gt 0 ] || { echo "No hay audio en $ORIG"; exit 1; }
[ ${#ARCH[@]} -ge 10 ] || echo "AVISO: solo ${#ARCH[@]} canciones; el enunciado pide al menos 10."
[ ${#ARCH[@]} -le 32 ] || echo "AVISO: el reproductor lista como maximo 32 (PLAYLIST_MAX)."

etiqueta() {  # $1 archivo, $2 clave -> valor (formato o stream)
    ffprobe -v error -show_entries "format_tags=$2:stream_tags=$2" \
        -of default=nw=1:nk=1 "$1" | head -n1
}
ascii() {     # tildes fuera, solo caracteres seguros para el nombre de archivo
    iconv -f UTF-8 -t ASCII//TRANSLIT 2>/dev/null <<<"$1" |
        tr -cd 'A-Za-z0-9 ._()-' | sed 's/  */ /g; s/^ //; s/ $//' | cut -c1-50
}

i=0
for f in "${ARCH[@]}"; do
    i=$((i + 1))
    if [ -n "${FS:-}" ]; then fs=$FS; ch=${CANALES:-2}
    elif [ $i -le 4 ]; then fs=44100; ch=2
    elif [ $i -le 7 ]; then fs=16000; ch=2
    elif [ $i -le 9 ]; then fs=8000;  ch=1
    else fs=16000; ch=1; fi

    a=$(basename "$f")
    [ -n "${C_FS[$a]:-}" ] && fs=${C_FS[$a]}
    [ -n "${C_CH[$a]:-}" ] && ch=${C_CH[$a]}
    case "$fs:$ch" in 8000:[12]|16000:[12]|44100:[12]) ;;
        *) echo "ERROR: $a: fs=$fs canales=$ch (solo 8000/16000/44100 y 1/2)"; exit 1;; esac
    base=${a%.*}; base=${base//_/ }; base=${base#[0-9][0-9] }   # "01_A_-_B" -> "A - B"
    tit=${C_TIT[$a]:-$(etiqueta "$f" title)}
    art=${C_ART[$a]:-$(etiqueta "$f" artist)}
    alb=${C_ALB[$a]:-$(etiqueta "$f" album)}
    if [ -z "$tit" ]; then
        if [[ "$base" == *" - "* ]]; then
            [ -n "$art" ] || art=${base%% - *}
            tit=${base#* - }
        else tit=$base; fi
    fi
    [ -n "$art" ] || art="Desconocido"
    [ -n "$alb" ] || alb=$ALBUM_DEF
    nom=$(ascii "$tit"); [ -n "$nom" ] || nom="cancion"
    sal=$(printf '%s/%02d - %s.wav' "$DEST" "$i" "$nom")

    # -vn: descarta la portada (un WAV solo admite audio).
    # -map_metadata -1 + -metadata: escribe exactamente INAM/IART/IPRD.
    # -fflags +bitexact: no agrega la etiqueta ISFT "Lavf..." al LIST/INFO.
    ffmpeg -hide_banner -loglevel error -y -i "$f" -vn -map_metadata -1 \
        -ac "$ch" -ar "$fs" -sample_fmt s16 -c:a pcm_s16le \
        -af "aresample=resampler=soxr" -fflags +bitexact \
        -metadata title="$tit" -metadata artist="$art" -metadata album="$alb" \
        "$sal" 2>/dev/null ||
    ffmpeg -hide_banner -loglevel error -y -i "$f" -vn -map_metadata -1 \
        -ac "$ch" -ar "$fs" -sample_fmt s16 -c:a pcm_s16le -fflags +bitexact \
        -metadata title="$tit" -metadata artist="$art" -metadata album="$alb" "$sal"
done

echo
printf '%-34s %6s %3s %6s %7s  %s\n' ARCHIVO FS CH MM:SS MiB "TITULO / ARTISTA / ALBUM"
total=0
for w in "$DEST"/*.wav; do
    read -r fs ch < <(ffprobe -v error -select_streams a:0 \
        -show_entries stream=sample_rate,channels -of csv=p=0 "$w" | tr ',' ' ')
    dur=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$w")
    b=$(stat -c %s "$w"); total=$((total + b))
    printf '%-34.34s %6s %3s %6s %7.1f  %s / %s / %s\n' "$(basename "$w")" "$fs" "$ch" \
        "$(awk -v d="$dur" 'BEGIN{printf "%d:%02d", d/60, d%60}')" \
        "$(awk -v b="$b" 'BEGIN{print b/1048576}')" \
        "$(etiqueta "$w" title)" "$(etiqueta "$w" artist)" "$(etiqueta "$w" album)"
done
mib=$((total / 1048576))
echo "Total: $mib MiB de $LIMITE_MIB MiB disponibles"
[ $mib -le $LIMITE_MIB ] || { echo "ERROR: no cabe en la FAT; usa canciones mas cortas o mas a 16/8 kHz"; exit 1; }
