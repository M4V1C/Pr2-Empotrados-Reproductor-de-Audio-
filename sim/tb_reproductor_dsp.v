// =====================================================================
// tb_reproductor_dsp.v -- audio_dsp con la MISMA secuencia de accesos que el programa final
// del Nios (sw/niosv/app/reproductor/main.c): configurar_cancion (coeficientes, FS, TRACK,
// CTRL con TIME_CLR|HIST_CLR), GAIN desde el potenciometro y, por trama, escribir SAMPLE_IN y
// leer SAMPLE_OUT respetando waitrequest (como el Nios). Verilog-2001 (Icarus).
//   P1: respuesta al impulso con el FIR de 8 kHz y GAIN de la tabla (nivel 48 y 63)
//   P2: bypass (filtro 0/2/3: FIR_EN = 0) con GAIN
//   P3: el tiempo cuenta tramas reales: 8000 pares a FS = 8000 -> TIME = 00:01
//   P4: el Nios queda detenido por waitrequest mientras el FIR calcula (>= 60 ciclos)
// =====================================================================
`timescale 1ns/1ps
module tb_reproductor_dsp;
    reg clk = 0, rst = 1;
    always #10 clk = ~clk;                       // 50 MHz

    reg  [5:0]  address = 0;
    reg         read = 0, write = 0;
    reg  [31:0] writedata = 0;
    wire [31:0] readdata;
    wire        waitrequest;
    wire [6:0]  h0, h1, h2, h3, h4, h5;

    audio_dsp dut (.clk(clk), .rst(rst), .avs_address(address), .avs_read(read),
                   .avs_write(write), .avs_writedata(writedata), .avs_readdata(readdata),
                   .avs_waitrequest(waitrequest), .hex0(h0), .hex1(h1), .hex2(h2),
                   .hex3(h3), .hex4(h4), .hex5(h5));

    localparam A_CTRL = 1, A_SIN = 3, A_SOUT = 4, A_GAIN = 5, A_FS = 6, A_TIME = 7,
               A_TRACK = 8, A_COEF0 = 32;
    localparam FIR_EN = 1, HIST_CLR = 2, TIME_EN = 4, TIME_CLR = 8, HEX_EN = 16;

    integer espera;                              // ciclos de waitrequest del ultimo acceso
    // Maestro Avalon como el data_manager del Nios: mantiene la orden mientras waitrequest = 1
    task wr(input [5:0] a, input [31:0] d);
        begin
            @(negedge clk); address = a; writedata = d; write = 1; espera = 0;
            @(posedge clk); while (waitrequest) begin espera = espera + 1; @(posedge clk); end
            @(negedge clk); write = 0;
        end
    endtask
    task rd(input [5:0] a, output [31:0] d);
        begin
            @(negedge clk); address = a; read = 1; espera = 0;
            #1; while (waitrequest) begin @(posedge clk); #1; espera = espera + 1; end
            d = readdata;
            @(posedge clk); @(negedge clk); read = 0;
        end
    endtask

    reg [15:0] coef [0:31];
    reg [31:0] y;
    integer k, fallos = 0, n_ok = 0, max_espera = 0;
    integer g, esperado, acc;

    function integer sat16(input integer v);
        sat16 = v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
    endfunction
    // modelo de ganancia.v: (x * g) >>> 12 con saturacion
    function integer gan(input integer x, input integer gq);
        integer p;
        begin p = x * gq; gan = sat16(p >>> 12); end
    endfunction

    task comparar(input [255:0] que, input integer obtenido, input integer esp);
        begin
            if (obtenido !== esp) begin
                fallos = fallos + 1;
                $display("FALLO %0s: obtenido %0d, esperado %0d", que, obtenido, esp);
            end else n_ok = n_ok + 1;
        end
    endtask

    initial begin
        $readmemh("vectors/coefs_8000.hex", coef);
        repeat (4) @(posedge clk); rst = 0;

        // ---- configurar_cancion(8000, ..., 3) ----
        for (k = 0; k < 32; k = k + 1) wr(A_COEF0 + k, {16'd0, coef[k]});
        wr(A_FS, 8000);
        wr(A_TRACK, 3);
        wr(A_CTRL, FIR_EN | TIME_EN | HEX_EN | TIME_CLR | HIST_CLR);

        // ---- P1: impulso por el FIR, GAIN de la tabla (nivel 63 -> 32767>>3, nivel 48 -> 18256>>3)
        g = 32767 >> 3;
        wr(A_GAIN, g);
        for (k = 0; k < 40; k = k + 1) begin
            if (k == 20) begin g = 18256 >> 3; wr(A_GAIN, g); end
            // L = impulso 32767 en k = 0 y k = 20; R = -16384 (impulso negativo)
            wr(A_SIN, (k == 0 || k == 20) ? {16'hC000, 16'h7FFF} : 32'd0);
            rd(A_SOUT, y);
            if (espera > max_espera) max_espera = espera;
            // modelo de fir_pbajo: suma de h[j] * x[k-j] (x = impulsos en 0 y 20), un solo
            // redondeo (+2^14, >>> 15) y saturacion; despues la ganancia
            acc = 0;
            if (k < 32) acc = acc + $signed(coef[k]) * 32767;
            if (k >= 20 && k - 20 < 32) acc = acc + $signed(coef[k - 20]) * 32767;
            comparar("P1 L", $signed(y[15:0]), gan(sat16((acc + 16384) >>> 15), g));
            acc = 0;
            if (k < 32) acc = acc + $signed(coef[k]) * (-16384);
            if (k >= 20 && k - 20 < 32) acc = acc + $signed(coef[k - 20]) * (-16384);
            comparar("P1 R", $signed(y[31:16]), gan(sat16((acc + 16384) >>> 15), g));
        end

        // ---- P2: bypass (filtro 0, 2 o 3 en el Nios: FIR_EN = 0) con GAIN = 2282 ----
        wr(A_CTRL, TIME_EN | HEX_EN | HIST_CLR);
        wr(A_SIN, {16'd1000, 16'hF000});   // R = 1000, L = -4096
        rd(A_SOUT, y);
        comparar("P2 L", $signed(y[15:0]), gan(-4096, g));
        comparar("P2 R", $signed(y[31:16]), gan(1000, g));
        comparar("P2 sin espera en bypass", espera, 0);

        // ---- P3: tiempo = tramas reales / FS ----
        wr(A_CTRL, TIME_EN | HEX_EN | TIME_CLR);
        for (k = 0; k < 8000; k = k + 1) wr(A_SIN, 32'd0);
        rd(A_TIME, y);
        comparar("P3 segundos tras 8000 tramas", y[5:0], 1);
        comparar("P3 minutos", y[14:8], 0);

        // ---- P4: waitrequest del FIR ----
        comparar("P4 el Nios espera el FIR (>= 60 ciclos)", (max_espera >= 60) ? 1 : 0, 1);
        $display("espera maxima por waitrequest: %0d ciclos", max_espera);

        $display("RESULTADO: %0s (%0d comparaciones, %0d fallos)", fallos ? "FALLO" : "OK", n_ok + fallos, fallos);
        $finish;
    end
endmodule
