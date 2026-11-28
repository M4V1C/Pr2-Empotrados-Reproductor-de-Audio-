// =====================================================================
// de1_soc_top.v -- Tope del diseno en la DE1-SoC
// El tope es el "cableado" entre los pines fisicos de la tarjeta y el
// sistema generado por Platform Designer (soc_system). Los nombres de
// los puertos coinciden con los del .qsf (CLOCK_50, KEY, LEDR, ...).
//
// Fase 1: reloj, reset y dos LED de diagnostico generados en HW.
// Fase 2a: displays HEX0..HEX5 desde audio_dsp.
// Fase 2b: KEY, SW y LEDR[7:0] a traves de PIO del Nios.
// =====================================================================
module de1_soc_top (
    input  wire        CLOCK_50,
    input  wire [3:0]  KEY,        // activos en bajo -> pio_key (IRQ por flanco)
    input  wire [9:0]  SW,         // -> pio_sw
    output wire [9:0]  LEDR,       // [7:0] <- pio_ledr; [9:8] diagnostico
    // Displays de 7 segmentos, activos en bajo; bit 0 = segmento a ... bit 6 = g
    // HEX1..HEX0 = segundos, HEX3..HEX2 = minutos, HEX5..HEX4 = cancion
    output wire [6:0]  HEX0,
    output wire [6:0]  HEX1,
    output wire [6:0]  HEX2,
    output wire [6:0]  HEX3,
    output wire [6:0]  HEX4,
    output wire [6:0]  HEX5
);

    // -----------------------------------------------------------------
    // Reset de encendido (power-on reset, POR)
    // Los 4 KEY se necesitan para el reproductor (play/pausa, stop,
    // anterior, siguiente), asi que el reset no sale de un boton:
    // un contador arranca en 0 al configurarse la FPGA (los registros de
    // Cyclone V aceptan valor inicial) y mantiene reset_n = 0 durante
    // 2^20 ciclos (~21 ms a 50 MHz).
    // -----------------------------------------------------------------
    reg [20:0] por_cnt = 21'd0;
    wire       por_done = por_cnt[20];

    always @(posedge CLOCK_50)
        if (!por_done)
            por_cnt <= por_cnt + 21'd1;

    // -----------------------------------------------------------------
    // Latido en hardware: LEDR[9] parpadea (~1,5 Hz) si la FPGA esta
    // configurada y CLOCK_50 corre, sin importar lo que haga el Nios.
    // -----------------------------------------------------------------
    reg [24:0] hb_cnt = 25'd0;
    always @(posedge CLOCK_50)
        hb_cnt <= hb_cnt + 25'd1;

    assign LEDR[9]   = hb_cnt[24];
    assign LEDR[8]   = por_done;   // encendido = reset liberado

    // -----------------------------------------------------------------
    // Sistema de Platform Designer
    // -----------------------------------------------------------------
    soc_system u_soc (
        .clk_clk            (CLOCK_50),
        .reset_reset_n      (por_done),
        // Fase 2a: conduit de audio_dsp (time_7seg) a los displays
        .audio_dsp_hex_hex0 (HEX0),
        .audio_dsp_hex_hex1 (HEX1),
        .audio_dsp_hex_hex2 (HEX2),
        .audio_dsp_hex_hex3 (HEX3),
        .audio_dsp_hex_hex4 (HEX4),
        .audio_dsp_hex_hex5 (HEX5),
        // Fase 2b: PIO
        .key_export         (KEY),
        .sw_export          (SW),
        .ledr_export        (LEDR[7:0])
    );

endmodule
