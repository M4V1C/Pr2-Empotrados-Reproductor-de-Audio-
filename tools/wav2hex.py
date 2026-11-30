#!/usr/bin/env python3
"""
Convierte un WAV PCM de 16 bits, mono, en la imagen .hex de la ROM de
audio de prueba (fase 3b). Proyecto II CE-1113 (P2).

Uso:  python3 tools/wav2hex.py entrada.wav hw/quartus/audio_rom.hex [bytes_rom]

Formato de la ROM (palabras de 32 bits, little-endian como el Nios V):
  palabra 0      : numero de muestras N
  palabra 1      : frecuencia de muestreo fs del archivo (Hz)
  palabras 2...  : muestras int16, dos por palabra
                   (muestra par en los bits 15:0, impar en los 31:16)
  resto          : ceros

Formato del .hex: Intel HEX, un registro por palabra (4 bytes de datos),
direcciones en PALABRAS, bytes de cada registro del mas significativo al
menos significativo. Es lo mismo que genera elf2hex -w 32 -r 4 para la
RAM del Nios, y lo que Quartus usa para inicializar memorias de 32 bits.
"""
import struct
import sys
import wave

def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    wav, salida = sys.argv[1], sys.argv[2]
    rom_bytes = int(sys.argv[3]) if len(sys.argv) > 3 else 131072

    with wave.open(wav, 'rb') as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2:
            sys.exit(f'El WAV debe ser mono de 16 bits (tiene {w.getnchannels()} '
                     f'canales y {8 * w.getsampwidth()} bits). Use ffmpeg -ac 1 -sample_fmt s16')
        fs = w.getframerate()
        datos = w.readframes(w.getnframes())

    muestras = list(struct.unpack(f'<{len(datos) // 2}h', datos))
    cabida = (rom_bytes - 8) // 2
    if len(muestras) > cabida:
        print(f'Aviso: {len(muestras)} muestras no caben; se recortan a {cabida}')
        muestras = muestras[:cabida]
    if len(muestras) % 2:
        muestras.append(0)

    palabras = [len(muestras), fs]
    for i in range(0, len(muestras), 2):
        palabras.append((muestras[i] & 0xFFFF) | ((muestras[i + 1] & 0xFFFF) << 16))
    palabras += [0] * (rom_bytes // 4 - len(palabras))
    if len(palabras) > 0x10000:
        sys.exit('ROM demasiado grande para direcciones de 16 bits en el .hex')

    with open(salida, 'w', newline='\n') as f:
        for dir_pal, v in enumerate(palabras):
            reg = [4, (dir_pal >> 8) & 0xFF, dir_pal & 0xFF, 0,
                   (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF]
            chk = (-sum(reg)) & 0xFF
            f.write(':' + ''.join(f'{b:02X}' for b in reg) + f'{chk:02X}\n')
        f.write(':00000001FF\n')

    pico = max(abs(m) for m in muestras) if muestras else 0
    print(f'{len(muestras)} muestras a {fs} Hz = {len(muestras) / fs:.2f} s; '
          f'pico {pico} ({100 * pico / 32768:.0f} % de escala); '
          f'ROM {rom_bytes} B -> {salida}')

if __name__ == '__main__':
    main()
