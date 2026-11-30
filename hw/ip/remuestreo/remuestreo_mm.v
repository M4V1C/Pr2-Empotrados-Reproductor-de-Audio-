// =====================================================================================================
//            ~~~~~ remuestreo_mm: remuestreador como periferico Avalon-MM (opcion C1) ~~~~~
//
// Proyecto II CE-1113 (P2). Envuelve a remuestreo_core con registros que ve el Nios V: el Nios
// escribe tramas de entrada (a la frecuencia del archivo) y lee tramas de salida (a la del codec).
// El nucleo hace la interpolacion (los dos productos) en hardware.
//
// -----------------------------------------------------------------------------------------------------
// Interfaces para Platform Designer (remuestreo_mm_hw.tcl)
// -----------------------------------------------------------------------------------------------------
//  clk, rst (activo en ALTO)
//  avalon_slave: 32 bits, direccionamiento por PALABRA (8 palabras = 32 bytes), latencia de
//                lectura 0, waitrequest siempre en 0 (todo responde en un ciclo).
//
// -----------------------------------------------------------------------------------------------------
// Mapa de registros (offset en BYTES; avs_address = offset / 4)
// -----------------------------------------------------------------------------------------------------
//  0x00  ID       RO  0x52534D31 ("RSM1")
//  0x04  CTRL     WO  [0] CLEAR: escribir 1 pone x0 = x1 = 0, fase = 2.0 y borra ERR
//  0x08  PASO     RW  [24:0] fs_entrada / fs_salida en Q24 (se escribe una vez por cancion)
//  0x0C  ENTRADA  WO  [15:0] L, [31:16] R. Escribir entrega una trama de entrada al nucleo.
//                     Si el nucleo no la necesitaba (in_ready = 0) se descarta y se marca ERR.
//  0x10  SALIDA   RO  [15:0] L, [31:16] R. Leer devuelve la trama interpolada y avanza la fase.
//                     Si no habia salida lista (out_valid = 0) devuelve 0 y marca ERR.
//  0x14  ESTADO   RO  [0] NECESITA (in_ready), [1] LISTA (out_valid), [2] ERR (pegajoso)
//
// Uso desde el Nios (sw/niosv/src/remuestreo.c): el programa lleva su propia copia de la fase
// (solo sumas), asi sabe cuantas entradas empujar antes de cada lectura sin leer ESTADO:
//     while (fase >= 1.0) { fase -= 1.0; ENTRADA = siguiente(); }
//     y = SALIDA;  fase += paso;
// ESTADO y ERR existen para depurar y para que el testbench compruebe que el protocolo se
// respeta (con el uso correcto, ERR nunca se enciende).
// =====================================================================================================
`timescale 1ns/1ps

module remuestreo_mm (
    input  wire        clk,
    input  wire        rst,
    input  wire [2:0]  avs_address,
    input  wire        avs_read,
    input  wire        avs_write,
    input  wire [31:0] avs_writedata,
    output reg  [31:0] avs_readdata,
    output wire        avs_waitrequest
);
    localparam [2:0] A_ID = 3'd0, A_CTRL = 3'd1, A_PASO = 3'd2, A_ENTRADA = 3'd3,
                     A_SALIDA = 3'd4, A_ESTADO = 3'd5;
    localparam [31:0] ID_VALOR = 32'h52534D31; // "RSM1"

    assign avs_waitrequest = 1'b0;

    reg  [24:0] paso_q;
    reg         err;

    wire        in_ready, out_valid;
    wire [31:0] out_data;

    wire wr_ctrl    = avs_write && avs_address == A_CTRL;
    wire wr_entrada = avs_write && avs_address == A_ENTRADA;
    wire rd_salida  = avs_read  && avs_address == A_SALIDA;
    wire clear      = wr_ctrl && avs_writedata[0];

    remuestreo_core u_core (
        .clk       (clk),
        .rst       (rst),
        .clear     (clear),
        .paso      (paso_q),
        .in_valid  (wr_entrada),
        .in_data   (avs_writedata),
        .in_ready  (in_ready),
        .out_valid (out_valid),
        .out_data  (out_data),
        .out_ready (rd_salida)
    );

    always @(posedge clk) begin
        if (rst) begin
            paso_q <= 25'd1 << 24;
            err    <= 1'b0;
        end else begin
            if (avs_write && avs_address == A_PASO)
                paso_q <= avs_writedata[24:0];
            if (clear)
                err <= 1'b0;
            else if ((wr_entrada && !in_ready) || (rd_salida && !out_valid))
                err <= 1'b1;
        end
    end

    always @(*) begin
        case (avs_address)
            A_ID:     avs_readdata = ID_VALOR;
            A_PASO:   avs_readdata = {7'd0, paso_q};
            A_SALIDA: avs_readdata = out_valid ? out_data : 32'd0;
            A_ESTADO: avs_readdata = {29'd0, err, out_valid, in_ready};
            default:  avs_readdata = 32'd0;
        endcase
    end
endmodule
