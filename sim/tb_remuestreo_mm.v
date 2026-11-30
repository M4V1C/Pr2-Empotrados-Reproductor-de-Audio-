// =====================================================================================================
// tb_remuestreo_mm.v -- Verificacion de remuestreo_mm (periferico Avalon-MM, opcion C1)
//
// Hace lo mismo que hara el Nios (sw/niosv/src/remuestreo.c en modo hardware):
//   escribe PASO y CTRL.CLEAR; por cada salida lleva su copia de la fase, escribe en ENTRADA
//   las tramas que hagan falta y lee SALIDA. Entre accesos deja ciclos libres al azar (el Nios
//   no accede en ciclos consecutivos). Las salidas se comparan contra el modelo en C.
// Ademas comprueba: ID, lectura de PASO, que ERR quede en 0 con el uso correcto, que leer
// SALIDA sin salida lista devuelva 0 y encienda ERR, y que CLEAR reinicie todo (se repite el
// comienzo del caso y debe dar las mismas salidas).
// Plusargs: +caso=<prefijo>. Imprime "RESULTADO: OK" o "RESULTADO: FALLO".
// =====================================================================================================
`timescale 1ns/1ps

module tb_remuestreo_mm;
    reg clk = 0;
    always #10 clk = ~clk;

    reg         rst;
    reg  [2:0]  address;
    reg         read, write;
    reg  [31:0] writedata;
    wire [31:0] readdata;
    wire        waitrequest;

    remuestreo_mm dut (
        .clk(clk), .rst(rst), .avs_address(address), .avs_read(read), .avs_write(write),
        .avs_writedata(writedata), .avs_readdata(readdata), .avs_waitrequest(waitrequest)
    );

    localparam A_ID = 0, A_CTRL = 1, A_PASO = 2, A_ENTRADA = 3, A_SALIDA = 4, A_ESTADO = 5;
    localparam [31:0] UNO = 32'd1 << 24;

    localparam MAX = 1 << 16;
    reg [31:0] ent [0:MAX-1];
    reg [31:0] esp [0:MAX-1];
    reg [1023:0] caso;
    reg [8*1100-1:0] nombre;
    integer n_in, n_out, paso_i, fd, r, errores, semilla;
    reg [31:0] dato;

    // ----------------------------------------------------------------- BFM Avalon-MM (lat. 0)
    task libres;
        integer k;
        begin
            k = ($random(semilla) & 32'h7fffffff) % 4;
            repeat (k) @(posedge clk);
        end
    endtask

    task escribir(input [2:0] a, input [31:0] d);
        begin
            #1 address = a; writedata = d; write = 1;
            @(posedge clk);
            while (waitrequest) @(posedge clk);
            #1 write = 0; writedata = 32'hxxxxxxxx;
        end
    endtask

    task leer(input [2:0] a, output [31:0] d);
        begin
            #1 address = a; read = 1;
            @(posedge clk);
            while (waitrequest) @(posedge clk);
            d = readdata;   // latencia 0: el dato vale en el flanco que cierra la lectura
            #1 read = 0;
        end
    endtask

    task comprobar(input [31:0] obtenido, input [31:0] esperado, input [8*40-1:0] que);
        begin
            if (obtenido !== esperado) begin
                if (errores < 10) $display("FALLO %0s: %h, esperado %h", que, obtenido, esperado);
                errores = errores + 1;
            end
        end
    endtask

    // Recorre el caso como el driver del Nios: devuelve cuantas salidas comparo
    task correr(input integer max_salidas, output integer comparadas);
        reg [31:0] fase;
        integer i_in, i_out;
        begin
            escribir(A_PASO, paso_i);
            escribir(A_CTRL, 32'd1);           // CLEAR
            fase = 2 * UNO; i_in = 0; i_out = 0;
            while (i_out < max_salidas) begin
                while (fase >= UNO) begin
                    fase = fase - UNO;
                    libres;
                    escribir(A_ENTRADA, ent[i_in]);
                    i_in = i_in + 1;
                end
                libres;
                leer(A_SALIDA, dato);
                comprobar(dato, esp[i_out], "salida");
                fase = fase + paso_i;
                i_out = i_out + 1;
            end
            comparadas = i_out;
        end
    endtask

    integer comp1, comp2;
    initial begin
        if (!$value$plusargs("caso=%s", caso)) begin
            $display("Falta +caso=<prefijo>");
            $finish;
        end
        $sformat(nombre, "%0s.txt", caso);
        fd = $fopen(nombre, "r");
        r = $fscanf(fd, "%d %d %d", paso_i, n_in, n_out);
        $fclose(fd);
        $sformat(nombre, "%0s_in.hex", caso);
        $readmemh(nombre, ent, 0, n_in - 1);
        $sformat(nombre, "%0s_out.hex", caso);
        $readmemh(nombre, esp, 0, n_out - 1);

        errores = 0; semilla = 3;
        rst = 1; read = 0; write = 0; address = 0; writedata = 0;
        repeat (3) @(posedge clk);
        #1 rst = 0;

        leer(A_ID, dato);       comprobar(dato, 32'h52534D31, "ID");
        if (waitrequest !== 1'b0) begin $display("FALLO: waitrequest"); errores = errores + 1; end

        // Uso incorrecto: leer SALIDA recien limpiado (necesita entradas) -> 0 y ERR
        escribir(A_CTRL, 32'd1);
        leer(A_ESTADO, dato);   comprobar(dato, 32'h1, "ESTADO tras CLEAR");
        leer(A_SALIDA, dato);   comprobar(dato, 32'h0, "SALIDA sin lista");
        leer(A_ESTADO, dato);   comprobar(dato, 32'h5, "ESTADO con ERR");

        // Caso completo (CLEAR al inicio de correr() borra ERR)
        correr(n_out, comp1);
        leer(A_PASO, dato);     comprobar(dato, paso_i, "PASO");
        leer(A_ESTADO, dato);   comprobar(dato & 32'h4, 32'h0, "ERR tras uso correcto");

        // CLEAR a mitad de una cancion: repetir el comienzo debe dar lo mismo
        correr(n_out < 200 ? n_out : 200, comp2);
        leer(A_ESTADO, dato);   comprobar(dato & 32'h4, 32'h0, "ERR tras repetir");

        $display("%0s: paso %0d, %0d + %0d salidas comparadas por Avalon-MM", caso, paso_i, comp1, comp2);
        $display("RESULTADO: %s (%0d errores)", errores == 0 ? "OK" : "FALLO", errores);
        $finish;
    end
endmodule
