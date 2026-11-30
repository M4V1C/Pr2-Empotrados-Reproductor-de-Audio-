// =====================================================================================================
//              ~~~~~ remuestreo_core: conversion de frecuencia por interpolacion lineal ~~~~~
//
// Proyecto II CE-1113 (P2). Nucleo de hardware del remuestreador. Es la version en HDL de
// sw/niosv/src/remuestreo.c y da EXACTAMENTE los mismos resultados (bit a bit): el testbench
// sim/tb_remuestreo_core.v lo compara contra ese codigo en C.
//
// Por que existe: el Nios V/m es RV32I (sin multiplicador). Cada trama de salida necesita dos
// productos (x1 - x0) * frac, que en software son lazos de sumas y desplazamientos: a 48 kHz el
// Nios llegaba al 94 % de CPU y no alcanzaba el tiempo real (ver docs/metricas/metricas.tex,
// seccion "Perfilado del Nios V y particion del remuestreo"). Aqui los dos productos son dos
// multiplicadores 17x9 con signo (bloques DSP de la Cyclone V) y salen en el mismo ciclo.
//
// -----------------------------------------------------------------------------------------------------
// Algoritmo (igual que remuestreo.c)
// -----------------------------------------------------------------------------------------------------
//   fase: posicion de la salida entre x0 y x1, en punto fijo Q24 (1 << 24 = una muestra de entrada).
//   Mientras fase >= 1.0:  x0 <= x1;  x1 <= siguiente entrada;  fase <= fase - 1.0
//   Salida:                y = x0 + ((x1 - x0) * f8) >>> 8,   f8 = fase[23:16] (fraccion de 8 bits)
//                          fase <= fase + paso,   paso = fs_entrada / fs_salida en Q24
//   Al limpiar (clear): x0 = x1 = 0 y fase = 2.0, para que las dos primeras entradas llenen x0 y x1.
//   Cada canal (L = [15:0], R = [31:16]) se interpola por separado, con la misma fase.
//
// -----------------------------------------------------------------------------------------------------
// Interfaces: dos flujos Avalon-ST (valid/ready), una trama de 32 bits por transferencia
// -----------------------------------------------------------------------------------------------------
//   Entrada:  in_valid, in_data[31:0], in_ready.   in_ready = 1 cuando el nucleo necesita una
//             entrada (fase >= 1.0). Hay transferencia en el flanco con in_valid && in_ready.
//   Salida:   out_valid, out_data[31:0], out_ready. out_valid = 1 cuando hay una salida lista
//             (fase < 1.0). Hay transferencia en el flanco con out_valid && out_ready.
//   Nunca hay entrada y salida en el mismo ciclo (in_ready y out_valid son complementarios).
//   out_data es combinacional desde registros (x0, x1, fase): es valido todo el ciclo en que
//   out_valid = 1 y no cambia hasta la transferencia.
//
//   Con flujos Avalon-ST el mismo nucleo sirve para dos integraciones:
//     C1 (remuestreo_mm.v): el Nios empuja entradas y lee salidas por registros Avalon-MM.
//     C2 (futuro): entre una FIFO de entrada y la interfaz Avalon-ST de la IP de audio; el codec
//        jala las salidas a su ritmo (out_ready) sin pasar por el Nios.
//
// Restricciones: paso < 2.0 (25 bits), es decir fs_salida > fs_entrada / 2. En el reproductor
// se usa 44100 -> 48000 (paso 0.91875) y 16000 -> 32000 (paso 0.5).
// =====================================================================================================
`timescale 1ns/1ps

module remuestreo_core (
    input  wire        clk,
    input  wire        rst,        // activo en alto, sincrono
    input  wire        clear,      // pulso: x0 = x1 = 0, fase = 2.0
    input  wire [24:0] paso,       // fs_entrada / fs_salida en Q24 (< 2.0)

    input  wire        in_valid,
    input  wire [31:0] in_data,    // [15:0] = L, [31:16] = R (int16)
    output wire        in_ready,

    output wire        out_valid,
    output wire [31:0] out_data,
    input  wire        out_ready
);
    localparam [25:0] UNO = 26'd1 << 24;
    localparam [25:0] DOS = 26'd2 << 24;

    // fase < 2.0 + paso < 4.0: 26 bits
    reg  [25:0] fase;
    reg  [31:0] x0, x1;

    assign in_ready  = (fase >= UNO);
    assign out_valid = !in_ready;

    // ---------------------------------------------------------------------------------------------
    // Interpolacion de un canal: y = a + ((b - a) * f) >>> 8
    //   b - a cabe en 17 bits con signo; f8 es sin signo (0..255) -> se extiende a 9 bits con signo.
    //   El producto cabe en 26 bits con signo; el desplazamiento aritmetico es el '>>' del C sobre
    //   int32. El resultado esta siempre entre a y b, asi que cabe en 16 bits (sin saturar).
    // ---------------------------------------------------------------------------------------------
    wire [7:0] f8 = fase[23:16];

    function [15:0] interp;
        input signed [15:0] a;
        input signed [15:0] b;
        input        [7:0]  f;
        reg signed [16:0] d;
        reg signed [25:0] p;
        reg signed [17:0] y;
        begin
            d = {b[15], b} - {a[15], a};
            p = d * $signed({1'b0, f});
            y = {{2{a[15]}}, a} + (p >>> 8);
            interp = y[15:0];
        end
    endfunction

    assign out_data[15:0]  = interp(x0[15:0],  x1[15:0],  f8);
    assign out_data[31:16] = interp(x0[31:16], x1[31:16], f8);

    always @(posedge clk) begin
        if (rst || clear) begin
            fase <= DOS;
            x0   <= 32'd0;
            x1   <= 32'd0;
        end else if (in_valid && in_ready) begin
            x0   <= x1;
            x1   <= in_data;
            fase <= fase - UNO;
        end else if (out_valid && out_ready) begin
            fase <= fase + {1'b0, paso};
        end
    end
endmodule
