// =====================================================================
// de1_soc_top.v -- Tope del diseno en la DE1-SoC
// El tope es el "cableado" entre los pines fisicos de la tarjeta y el
// sistema generado por Platform Designer (soc_system). Los nombres de
// los puertos coinciden con los del .qsf (CLOCK_50, KEY, LEDR, ...).
//
// Fase 1: reloj, reset y dos LED de diagnostico generados en HW.
// Fase 2a: displays HEX0..HEX5 desde audio_dsp.
// Fase 2b: KEY, SW y LEDR[7:0] a traves de PIO del Nios.
// Fase 3: codec de audio WM8731 (MCLK, I2S de salida e I2C).
// Fase 4: ADC LTC2308 por SPI (potenciometro de volumen).
// Fase 5: HPS (DDR3 y perifericos del ARM) y RAM compartida.
// T2.7: pantalla VGA de texto (80 x 60) para los metadatos.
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
    output wire [6:0]  HEX5,
    // Codec WM8731 (fase 3). El codec es maestro: genera BCLK y DACLRCK.
    output wire        AUD_XCK,       // MCLK 12,000 MHz desde audio_pll_0
    input  wire        AUD_BCLK,      // reloj de bit (del codec)
    input  wire        AUD_DACLRCK,   // reloj de canal = fs (del codec)
    output wire        AUD_DACDAT,    // datos serie hacia el DAC
    output wire        FPGA_I2C_SCLK, // I2C de configuracion del codec
    inout  wire        FPGA_I2C_SDAT,
    // ADC LTC2308 (fase 4), interfaz SPI. El conector J15 lleva sus 8 entradas.
    output wire        ADC_CS_N,      // CONVST en el LTC2308
    output wire        ADC_DIN,       // FPGA -> ADC (canal y modo)
    input  wire        ADC_DOUT,      // ADC -> FPGA (resultado de 12 bits)
    output wire        ADC_SCLK,
    // VGA (T2.7): DAC de video ADV7123 de la tarjeta, 640x480 a ~60 Hz
    output wire [7:0]  VGA_R,
    output wire [7:0]  VGA_G,
    output wire [7:0]  VGA_B,
    output wire        VGA_CLK,       // reloj de pixel (25 MHz) para el DAC
    output wire        VGA_HS,
    output wire        VGA_VS,
    output wire        VGA_BLANK_N,
    output wire        VGA_SYNC_N,
    // HPS (fase 5): DDR3 y E/S de los perifericos del ARM (pines dedicados).
    // Lista tomada del DE1-SoC Computer de FPGAcademy.
    output wire [14:0]   HPS_DDR3_ADDR,
    output wire [2:0]    HPS_DDR3_BA,
    output wire          HPS_DDR3_CAS_N,
    output wire          HPS_DDR3_CKE,
    output wire          HPS_DDR3_CK_N,
    output wire          HPS_DDR3_CK_P,
    output wire          HPS_DDR3_CS_N,
    output wire [3:0]    HPS_DDR3_DM,
    inout  wire [31:0]   HPS_DDR3_DQ,
    inout  wire [3:0]    HPS_DDR3_DQS_N,
    inout  wire [3:0]    HPS_DDR3_DQS_P,
    output wire          HPS_DDR3_ODT,
    output wire          HPS_DDR3_RAS_N,
    output wire          HPS_DDR3_RESET_N,
    input  wire          HPS_DDR3_RZQ,
    output wire          HPS_DDR3_WE_N,
    output wire          HPS_ENET_GTX_CLK,
    inout  wire          HPS_ENET_INT_N,
    output wire          HPS_ENET_MDC,
    inout  wire          HPS_ENET_MDIO,
    input  wire          HPS_ENET_RX_CLK,
    input  wire [3:0]    HPS_ENET_RX_DATA,
    input  wire          HPS_ENET_RX_DV,
    output wire [3:0]    HPS_ENET_TX_DATA,
    output wire          HPS_ENET_TX_EN,
    inout  wire [3:0]    HPS_FLASH_DATA,
    output wire          HPS_FLASH_DCLK,
    output wire          HPS_FLASH_NCSO,
    inout  wire          HPS_GSENSOR_INT,
    inout  wire [1:0]    HPS_GPIO,
    inout  wire          HPS_I2C_CONTROL,
    inout  wire          HPS_I2C1_SCLK,
    inout  wire          HPS_I2C1_SDAT,
    inout  wire          HPS_I2C2_SCLK,
    inout  wire          HPS_I2C2_SDAT,
    inout  wire          HPS_KEY,
    inout  wire          HPS_LED,
    output wire          HPS_SD_CLK,
    inout  wire          HPS_SD_CMD,
    inout  wire [3:0]    HPS_SD_DATA,
    output wire          HPS_SPIM_CLK,
    input  wire          HPS_SPIM_MISO,
    output wire          HPS_SPIM_MOSI,
    inout  wire          HPS_SPIM_SS,
    input  wire          HPS_UART_RX,
    output wire          HPS_UART_TX,
    inout  wire          HPS_CONV_USB_N,
    input  wire          HPS_USB_CLKOUT,
    inout  wire [7:0]    HPS_USB_DATA,
    input  wire          HPS_USB_DIR,
    input  wire          HPS_USB_NXT,
    output wire          HPS_USB_STP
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
        .ledr_export        (LEDR[7:0]),
        // Fase 3: audio
        .audio_clk_clk      (AUD_XCK),
        .audio_BCLK         (AUD_BCLK),
        .audio_DACLRCK      (AUD_DACLRCK),
        .audio_DACDAT       (AUD_DACDAT),
        .adc_sclk           (ADC_SCLK),
        .adc_cs_n           (ADC_CS_N),
        .adc_dout           (ADC_DOUT),
        .adc_din            (ADC_DIN),
        .vga_CLK            (VGA_CLK),
        .vga_HS             (VGA_HS),
        .vga_VS             (VGA_VS),
        .vga_BLANK          (VGA_BLANK_N),
        .vga_SYNC           (VGA_SYNC_N),
        .vga_R              (VGA_R),
        .vga_G              (VGA_G),
        .vga_B              (VGA_B),
        .av_config_SCLK     (FPGA_I2C_SCLK),
        .av_config_SDAT     (FPGA_I2C_SDAT),
        // Fase 5: HPS
        .memory_mem_a                      (HPS_DDR3_ADDR),
        .memory_mem_ba                     (HPS_DDR3_BA),
        .memory_mem_ck                     (HPS_DDR3_CK_P),
        .memory_mem_ck_n                   (HPS_DDR3_CK_N),
        .memory_mem_cke                    (HPS_DDR3_CKE),
        .memory_mem_cs_n                   (HPS_DDR3_CS_N),
        .memory_mem_ras_n                  (HPS_DDR3_RAS_N),
        .memory_mem_cas_n                  (HPS_DDR3_CAS_N),
        .memory_mem_we_n                   (HPS_DDR3_WE_N),
        .memory_mem_reset_n                (HPS_DDR3_RESET_N),
        .memory_mem_dq                     (HPS_DDR3_DQ),
        .memory_mem_dqs                    (HPS_DDR3_DQS_P),
        .memory_mem_dqs_n                  (HPS_DDR3_DQS_N),
        .memory_mem_odt                    (HPS_DDR3_ODT),
        .memory_mem_dm                     (HPS_DDR3_DM),
        .memory_oct_rzqin                  (HPS_DDR3_RZQ),
        .hps_io_hps_io_gpio_inst_GPIO35    (HPS_ENET_INT_N),
        .hps_io_hps_io_emac1_inst_TX_CLK   (HPS_ENET_GTX_CLK),
        .hps_io_hps_io_emac1_inst_TXD0     (HPS_ENET_TX_DATA[0]),
        .hps_io_hps_io_emac1_inst_TXD1     (HPS_ENET_TX_DATA[1]),
        .hps_io_hps_io_emac1_inst_TXD2     (HPS_ENET_TX_DATA[2]),
        .hps_io_hps_io_emac1_inst_TXD3     (HPS_ENET_TX_DATA[3]),
        .hps_io_hps_io_emac1_inst_RXD0     (HPS_ENET_RX_DATA[0]),
        .hps_io_hps_io_emac1_inst_MDIO     (HPS_ENET_MDIO),
        .hps_io_hps_io_emac1_inst_MDC      (HPS_ENET_MDC),
        .hps_io_hps_io_emac1_inst_RX_CTL   (HPS_ENET_RX_DV),
        .hps_io_hps_io_emac1_inst_TX_CTL   (HPS_ENET_TX_EN),
        .hps_io_hps_io_emac1_inst_RX_CLK   (HPS_ENET_RX_CLK),
        .hps_io_hps_io_emac1_inst_RXD1     (HPS_ENET_RX_DATA[1]),
        .hps_io_hps_io_emac1_inst_RXD2     (HPS_ENET_RX_DATA[2]),
        .hps_io_hps_io_emac1_inst_RXD3     (HPS_ENET_RX_DATA[3]),
        .hps_io_hps_io_qspi_inst_IO0       (HPS_FLASH_DATA[0]),
        .hps_io_hps_io_qspi_inst_IO1       (HPS_FLASH_DATA[1]),
        .hps_io_hps_io_qspi_inst_IO2       (HPS_FLASH_DATA[2]),
        .hps_io_hps_io_qspi_inst_IO3       (HPS_FLASH_DATA[3]),
        .hps_io_hps_io_qspi_inst_SS0       (HPS_FLASH_NCSO),
        .hps_io_hps_io_qspi_inst_CLK       (HPS_FLASH_DCLK),
        .hps_io_hps_io_gpio_inst_GPIO61    (HPS_GSENSOR_INT),
        .hps_io_hps_io_gpio_inst_GPIO40    (HPS_GPIO[0]),
        .hps_io_hps_io_gpio_inst_GPIO41    (HPS_GPIO[1]),
        .hps_io_hps_io_gpio_inst_GPIO48    (HPS_I2C_CONTROL),
        .hps_io_hps_io_i2c0_inst_SDA       (HPS_I2C1_SDAT),
        .hps_io_hps_io_i2c0_inst_SCL       (HPS_I2C1_SCLK),
        .hps_io_hps_io_i2c1_inst_SDA       (HPS_I2C2_SDAT),
        .hps_io_hps_io_i2c1_inst_SCL       (HPS_I2C2_SCLK),
        .hps_io_hps_io_gpio_inst_GPIO54    (HPS_KEY),
        .hps_io_hps_io_gpio_inst_GPIO53    (HPS_LED),
        .hps_io_hps_io_sdio_inst_CMD       (HPS_SD_CMD),
        .hps_io_hps_io_sdio_inst_D0        (HPS_SD_DATA[0]),
        .hps_io_hps_io_sdio_inst_D1        (HPS_SD_DATA[1]),
        .hps_io_hps_io_sdio_inst_CLK       (HPS_SD_CLK),
        .hps_io_hps_io_sdio_inst_D2        (HPS_SD_DATA[2]),
        .hps_io_hps_io_sdio_inst_D3        (HPS_SD_DATA[3]),
        .hps_io_hps_io_spim1_inst_CLK      (HPS_SPIM_CLK),
        .hps_io_hps_io_spim1_inst_MOSI     (HPS_SPIM_MOSI),
        .hps_io_hps_io_spim1_inst_MISO     (HPS_SPIM_MISO),
        .hps_io_hps_io_spim1_inst_SS0      (HPS_SPIM_SS),
        .hps_io_hps_io_uart0_inst_RX       (HPS_UART_RX),
        .hps_io_hps_io_uart0_inst_TX       (HPS_UART_TX),
        .hps_io_hps_io_gpio_inst_GPIO09    (HPS_CONV_USB_N),
        .hps_io_hps_io_usb1_inst_D0        (HPS_USB_DATA[0]),
        .hps_io_hps_io_usb1_inst_D1        (HPS_USB_DATA[1]),
        .hps_io_hps_io_usb1_inst_D2        (HPS_USB_DATA[2]),
        .hps_io_hps_io_usb1_inst_D3        (HPS_USB_DATA[3]),
        .hps_io_hps_io_usb1_inst_D4        (HPS_USB_DATA[4]),
        .hps_io_hps_io_usb1_inst_D5        (HPS_USB_DATA[5]),
        .hps_io_hps_io_usb1_inst_D6        (HPS_USB_DATA[6]),
        .hps_io_hps_io_usb1_inst_D7        (HPS_USB_DATA[7]),
        .hps_io_hps_io_usb1_inst_CLK       (HPS_USB_CLKOUT),
        .hps_io_hps_io_usb1_inst_STP       (HPS_USB_STP),
        .hps_io_hps_io_usb1_inst_DIR       (HPS_USB_DIR),
        .hps_io_hps_io_usb1_inst_NXT       (HPS_USB_NXT)
    );

endmodule
