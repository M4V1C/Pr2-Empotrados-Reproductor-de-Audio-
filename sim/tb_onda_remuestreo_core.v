`timescale 1ns/1ps
// Diagrama de tiempo del nucleo: 44.1 -> 48 kHz, entradas en rampa (L=R=1000*k),
// productor y consumidor con valid/ready intermitentes (patron fijo para que se lea).
module tb;
  reg clk=0, rst=1, clear=0, in_valid=0, out_ready=0; reg [31:0] in_data=0;
  wire in_ready, out_valid; wire [31:0] out_data;
  remuestreo_core u(.clk(clk),.rst(rst),.clear(clear),.paso(25'd15414067),
    .in_valid(in_valid),.in_data(in_data),.in_ready(in_ready),
    .out_valid(out_valid),.out_data(out_data),.out_ready(out_ready));
  always #10 clk=~clk;
  integer c=0, k=1, f;
  // patrones (1 = activo) para ver la contrapresion
  reg [0:23] pv = 24'b1101_1011_1111_0111_1101_1111;
  reg [0:23] pr = 24'b0011_1011_0110_1111_0101_1110;
  initial begin
    f=$fopen("build/onda_core.csv"); $fdisplay(f,"ciclo,rst,in_valid,in_ready,in_data,out_valid,out_ready,out_data,fase,x0,x1");
    @(negedge clk); @(negedge clk); rst=0;
    for (c=0;c<24;c=c+1) begin
      in_valid=pv[c]; in_data={16'd1000*k[15:0],16'd1000*k[15:0]}; out_ready=pr[c];
      #1; $fdisplay(f,"%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d",c,rst,in_valid,in_ready,in_data[15:0],out_valid,out_ready,$signed(out_data[15:0]),u.fase,$signed(u.x0[15:0]),$signed(u.x1[15:0]));
      @(posedge clk); if (in_valid && in_ready) k=k+1; @(negedge clk);
    end
    $fclose(f); $finish;
  end
endmodule
