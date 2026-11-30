`timescale 1ns/1ps
// Diagrama del periferico usado como lo usa el Nios: CLEAR, PASO, dos ENTRADA, SALIDA, ...
module tb;
  reg clk=0, rst=1, rd=0, wr=0; reg [2:0] a=0; reg [31:0] wd=0; wire [31:0] rdat; wire wrq;
  remuestreo_mm u(.clk(clk),.rst(rst),.avs_address(a),.avs_read(rd),.avs_write(wr),
    .avs_writedata(wd),.avs_readdata(rdat),.avs_waitrequest(wrq));
  always #10 clk=~clk;
  integer f, c=0;
  task ciclo(input r, input w, input [2:0] ad, input [31:0] d);
    begin rd=r; wr=w; a=ad; wd=d; #1;
      $fdisplay(f,"%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d",c,a,wr,rd,$signed(wd[15:0]),$signed(rdat[15:0]),u.in_ready,u.out_valid,u.u_core.fase,u.err);
      c=c+1; @(posedge clk); @(negedge clk); end
  endtask
  initial begin
    f=$fopen("build/onda_mm.csv"); $fdisplay(f,"ciclo,address,write,read,writedata,readdata,in_ready,out_valid,fase,err");
    @(negedge clk); @(negedge clk); rst=0;
    ciclo(0,1,3'd2,32'd15414067);        // PASO = 44100/48000 en Q24 (0.91875)
    ciclo(0,1,3'd1,32'd1);               // CTRL = CLEAR: fase = 2.0
    ciclo(0,1,3'd3,{16'd1000,16'd1000}); // fase 2.0 >= 1: ENTRADA
    ciclo(0,1,3'd3,{16'd2000,16'd2000}); // fase 1.0 >= 1: ENTRADA
    ciclo(1,0,3'd4,0);                   // fase 0.0: SALIDA
    ciclo(0,0,3'd0,0);                   // el Nios hace otra cosa
    ciclo(1,0,3'd4,0);                   // fase 0.92: SALIDA
    ciclo(0,1,3'd3,{16'd3000,16'd3000}); // fase 1.84: ENTRADA
    ciclo(1,0,3'd4,0);                   // fase 0.84: SALIDA
    ciclo(0,1,3'd3,{16'd4000,16'd4000}); // fase 1.76: ENTRADA
    ciclo(1,0,3'd4,0);                   // fase 0.76: SALIDA
    ciclo(1,0,3'd5,0);                   // ESTADO: ERR = 0
    $fclose(f); $finish;
  end
endmodule
