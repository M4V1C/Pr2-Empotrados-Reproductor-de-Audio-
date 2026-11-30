// =====================================================================================================
// tb_remuestreo_core.v -- Verificacion aislada de remuestreo_core (Icarus Verilog)
//
// Compara el nucleo contra el modelo de referencia en C (sw/niosv/src/remuestreo.c, via
// sim/gen_remuestreo.c), bit a bit. Para probar el protocolo Avalon-ST, el productor (in_valid)
// y el consumidor (out_ready) se apagan al azar: el nucleo debe dar las mismas salidas sin
// importar cuando lleguen las entradas o cuando se lean las salidas (backpressure), que es
// justo la situacion de la integracion C2, donde el codec jala las muestras a su propio ritmo.
//
// Parametros (plusargs): +caso=<prefijo> (lee <prefijo>_in.hex, _out.hex y .txt)
//                        +p_in=<0..100> +p_out=<0..100> probabilidad (%) de valid/ready por ciclo
// Imprime "RESULTADO: OK" o "RESULTADO: FALLO".
// =====================================================================================================
`timescale 1ns/1ps

module tb_remuestreo_core;
    reg clk = 0;
    always #10 clk = ~clk;   // 50 MHz

    reg         rst, clear;
    reg  [24:0] paso;
    reg         in_valid, out_ready;
    reg  [31:0] in_data;
    wire        in_ready, out_valid;
    wire [31:0] out_data;

    remuestreo_core dut (
        .clk(clk), .rst(rst), .clear(clear), .paso(paso),
        .in_valid(in_valid), .in_data(in_data), .in_ready(in_ready),
        .out_valid(out_valid), .out_data(out_data), .out_ready(out_ready)
    );

    localparam MAX = 1 << 16;
    reg [31:0] ent [0:MAX-1];
    reg [31:0] esp [0:MAX-1];
    reg [1023:0] caso;
    reg [8*1100-1:0] nombre;
    integer n_in, n_out, p_in, p_out, paso_i, fd, r;
    integer i_in, i_out, errores, ciclos, semilla;
    reg [31:0] out_previo;
    reg        sostener;

    // Avalon-ST: mientras out_valid = 1 y no se acepta, out_data no puede cambiar
    always @(posedge clk) begin
        if (!rst && out_valid && !out_ready) begin
            sostener <= 1'b1;
            out_previo <= out_data;
        end else
            sostener <= 1'b0;
        if (!rst && sostener && out_valid && out_data !== out_previo) begin
            $display("FALLO: out_data cambio sin transferencia (%h -> %h)", out_previo, out_data);
            errores = errores + 1;
        end
        if (!rst && in_ready === out_valid) begin
            $display("FALLO: in_ready y out_valid deben ser complementarios");
            errores = errores + 1;
        end
    end

    initial begin
        if (!$value$plusargs("caso=%s", caso)) begin
            $display("Falta +caso=<prefijo>");
            $finish;
        end
        if (!$value$plusargs("p_in=%d", p_in))   p_in = 100;
        if (!$value$plusargs("p_out=%d", p_out)) p_out = 100;
        semilla = 7;

        $sformat(nombre, "%0s.txt", caso);
        fd = $fopen(nombre, "r");
        r = $fscanf(fd, "%d %d %d", paso_i, n_in, n_out);
        $fclose(fd);
        $sformat(nombre, "%0s_in.hex", caso);
        $readmemh(nombre, ent, 0, n_in - 1);
        $sformat(nombre, "%0s_out.hex", caso);
        $readmemh(nombre, esp, 0, n_out - 1);

        errores = 0; i_in = 0; i_out = 0; ciclos = 0; sostener = 0;
        paso = paso_i[24:0];
        rst = 1; clear = 0; in_valid = 0; out_ready = 0; in_data = 0;
        repeat (3) @(posedge clk);
        #1 rst = 0;

        while (i_out < n_out && ciclos < 20 * (n_in + n_out) + 100) begin
            // valores para el proximo flanco (cambian 1 ns despues del flanco anterior)
            in_valid  = (i_in < n_in) && (($random(semilla) & 32'h7fffffff) % 100 < p_in);
            in_data   = in_valid ? ent[i_in] : 32'hxxxxxxxx;
            out_ready = ($random(semilla) & 32'h7fffffff) % 100 < p_out;
            @(posedge clk);
            if (in_valid && in_ready)
                i_in = i_in + 1;
            if (out_valid && out_ready) begin
                if (out_data !== esp[i_out]) begin
                    if (errores < 10)
                        $display("FALLO salida %0d: hw %h, esperado %h", i_out, out_data, esp[i_out]);
                    errores = errores + 1;
                end
                i_out = i_out + 1;
            end
            ciclos = ciclos + 1;
            #1;
        end

        if (i_out != n_out) begin
            $display("FALLO: solo %0d de %0d salidas (bloqueo?)", i_out, n_out);
            errores = errores + 1;
        end
        $display("%0s: paso %0d, %0d entradas, %0d salidas comparadas, %0d ciclos, p_in %0d %%, p_out %0d %%",
                 caso, paso_i, i_in, i_out, ciclos, p_in, p_out);
        $display("RESULTADO: %s (%0d errores)", errores == 0 ? "OK" : "FALLO", errores);
        $finish;
    end
endmodule
