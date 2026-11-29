# ---- Parametros del HPS para la DE1-SoC (DDR3 1 GB a 400 MHz, E/S del HPS)
# Copiados de FPGAcademy Design_Examples (DE1-SoC Computer, Quartus 25.1):
#   Computer_Systems/common/scripts/common.tcl (ifup_add_arm_a9_hps) y
#   Computer_Systems/DE1-SoC/scripts/gen_arm_niosii_computer_system.tcl.
# Son la configuracion de memoria y pines probada en esta tarjeta: no editar a mano.
set_instance_parameter_value hps_0 CTL_ENABLE_BURST_INTERRUPT                       true
set_instance_parameter_value hps_0 CTL_ENABLE_BURST_TERMINATE                       true
set_instance_parameter_value hps_0 EMAC1_Mode                                       "RGMII"
set_instance_parameter_value hps_0 EMAC1_PinMuxing                                  "HPS I/O Set 0"
set_instance_parameter_value hps_0 F2SCLK_COLDRST_Enable                            false
set_instance_parameter_value hps_0 F2SCLK_DBGRST_Enable                             false
set_instance_parameter_value hps_0 F2SCLK_WARMRST_Enable                            false
set_instance_parameter_value hps_0 F2SDRAM_Type                                     ""
set_instance_parameter_value hps_0 F2SDRAM_Width                                    ""
set_instance_parameter_value hps_0 F2SINTERRUPT_Enable                              true
set_instance_parameter_value hps_0 FPGA_PERIPHERAL_OUTPUT_CLOCK_FREQ_EMAC0_GTX_CLK  100.0
set_instance_parameter_value hps_0 FPGA_PERIPHERAL_OUTPUT_CLOCK_FREQ_EMAC1_GTX_CLK  100.0
set_instance_parameter_value hps_0 FPGA_PERIPHERAL_OUTPUT_CLOCK_FREQ_EMAC0_MD_CLK   100.0
set_instance_parameter_value hps_0 FPGA_PERIPHERAL_OUTPUT_CLOCK_FREQ_EMAC1_MD_CLK   100.0
set_instance_parameter_value hps_0 I2C0_Mode                                        "I2C"
set_instance_parameter_value hps_0 I2C0_PinMuxing                                   "HPS I/O Set 0"
set_instance_parameter_value hps_0 I2C1_Mode                                        "I2C"
set_instance_parameter_value hps_0 I2C1_PinMuxing                                   "HPS I/O Set 0"
set_instance_parameter_value hps_0 MAX_PENDING_RD_CMD                               16
set_instance_parameter_value hps_0 MAX_PENDING_WR_CMD                               8
set_instance_parameter_value hps_0 MEM_CLK_FREQ                                     400.0
set_instance_parameter_value hps_0 MEM_CLK_FREQ_MAX                                 800.0
set_instance_parameter_value hps_0 MEM_COL_ADDR_WIDTH                               10
set_instance_parameter_value hps_0 MEM_DQ_WIDTH                                     32
set_instance_parameter_value hps_0 MEM_DRV_STR                                      "RZQ/6"
set_instance_parameter_value hps_0 MEM_ROW_ADDR_WIDTH                               15
set_instance_parameter_value hps_0 MEM_RTT_NOM                                      "RZQ/6"
set_instance_parameter_value hps_0 MEM_RTT_WR                                       "Dynamic ODT off"
set_instance_parameter_value hps_0 MEM_TINIT_US                                     500
set_instance_parameter_value hps_0 MEM_TMRD_CK                                      4
set_instance_parameter_value hps_0 MEM_TREFI_US                                     7.8
set_instance_parameter_value hps_0 MEM_TWTR                                         4
set_instance_parameter_value hps_0 MEM_WTCL                                         7
set_instance_parameter_value hps_0 MPU_EVENTS_Enable                                false
set_instance_parameter_value hps_0 REF_CLK_FREQ                                     25
set_instance_parameter_value hps_0 SDIO_Mode                                        "4-bit Data"
set_instance_parameter_value hps_0 SDIO_PinMuxing                                   "HPS I/O Set 0"
set_instance_parameter_value hps_0 SPIM1_Mode                                       "Single Slave Select"
set_instance_parameter_value hps_0 SPIM1_PinMuxing                                  "HPS I/O Set 0"
set_instance_parameter_value hps_0 STM_Enable                                       true
set_instance_parameter_value hps_0 UART0_Mode                                       "No Flow Control"
set_instance_parameter_value hps_0 UART0_PinMuxing                                  "HPS I/O Set 0"
set_instance_parameter_value hps_0 USB1_Mode                                        "SDR"
set_instance_parameter_value hps_0 USB1_PinMuxing                                   "HPS I/O Set 0"
set_instance_parameter_value hps_0 desired_mpu_clk_mhz                              800.0
set_instance_parameter_value hps_0 use_default_mpu_clk                              true
set_instance_parameter_value hps_0 GPIO_Enable                                      [list No No No No No No No No No Yes No No No No No No No No No No No No No No No No No No No No No No No No No Yes No No No No Yes Yes No No No No No No Yes No No No No Yes Yes No No No No No No Yes No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No No]
set_instance_parameter_value hps_0 MEM_TCL                                          7
set_instance_parameter_value hps_0 MEM_TFAW_NS                                      45.0
set_instance_parameter_value hps_0 MEM_TRAS_NS                                      36.0
set_instance_parameter_value hps_0 MEM_TRCD_NS                                      13.125
set_instance_parameter_value hps_0 MEM_TRFC_NS                                      300.0
set_instance_parameter_value hps_0 MEM_TRP_NS                                       13.125
set_instance_parameter_value hps_0 MEM_VENDOR                                       "Micron"
set_instance_parameter_value hps_0 QSPI_Mode                                        "1 SS"
set_instance_parameter_value hps_0 QSPI_PinMuxing                                   "HPS I/O Set 0"
set_instance_parameter_value hps_0 S2F_Width                                        3
set_instance_parameter_value hps_0 TIMING_BOARD_AC_SKEW                             0.02
set_instance_parameter_value hps_0 TIMING_BOARD_AC_TO_CK_SKEW                       0.01
set_instance_parameter_value hps_0 TIMING_BOARD_DQ_TO_DQS_SKEW                      0.05
set_instance_parameter_value hps_0 TIMING_BOARD_MAX_CK_DELAY                        0.03
set_instance_parameter_value hps_0 TIMING_BOARD_MAX_DQS_DELAY                       0.02
set_instance_parameter_value hps_0 TIMING_BOARD_SKEW_BETWEEN_DIMMS                  0.05
set_instance_parameter_value hps_0 TIMING_BOARD_SKEW_BETWEEN_DQS                    0.06
set_instance_parameter_value hps_0 TIMING_BOARD_SKEW_CKDQS_DIMM_MAX                 0.12
set_instance_parameter_value hps_0 TIMING_BOARD_SKEW_CKDQS_DIMM_MIN                 0.06
set_instance_parameter_value hps_0 TIMING_BOARD_SKEW_WITHIN_DQS                     0.01
set_instance_parameter_value hps_0 TIMING_TDH                                       65
set_instance_parameter_value hps_0 TIMING_TDQSCK                                    255
set_instance_parameter_value hps_0 TIMING_TDQSQ                                     125
set_instance_parameter_value hps_0 TIMING_TDS                                       30
set_instance_parameter_value hps_0 TIMING_TIH                                       140
set_instance_parameter_value hps_0 TIMING_TIS                                       190
set_instance_parameter_value hps_0 TIMING_TQSH                                      0.4
