// Description: This module is a wrapper for the DDR3 channel of the embedded
//              profile (Arty A7-35T), modelled on ddr4_channel_wrapper.sv.
//              It includes :
//                 - An optional System Cache (enabled if ENABLE_CACHE=1)
//                 - A datawidth converter to increase the datawidth to 128 bit (enabled if ENABLE_CACHE=0)
//                 - A clock converter from the main clock domain to the MIG ui_clk (81.25 MHz)
//                 - A DDR3 (MIG 7 Series) IP
//
//              Both the cache and the width converter sit in the main clock
//              domain, before the clock converter, so cache hits never cross
//              clocks. 128 bit is the MIG's native AXI width (16-bit DQ x 8).
//
//              It has the following sub-architecture:
//                                                 _____________
//                                                |   System    |
//   Main Clock Domain        /------------------>|    Cache    |---->|  Main Clock Domain                     ui_clk (81.25 MHz)
//   ADDR: MBUS_ADDR_WIDTH    | ENABLE_CACHE = 1  |_____________|     |  ADDR: MBUS_ADDR_WIDTH  ____________   ADDR: 28 bit     ____________
//   DATA: MBUS_DATA_WIDTH    |                                       |  DATA: 128             |   Clock    |  DATA: 128 bit   |    DDR3    |
// ------------------------ ->|                                       |----------------------->| Converter  |----------------->|    MIG     |
//         s_axi              |                     _____________     |      to_clk_conv       |____________|  clk_conv_to_mig |____________|
//                            | ENABLE_CACHE = 0   |    Dwidth   |    |
//                            \------------------->|  Converter  |--->|
//                                                 |_____________|
//
//              Clocking and reset:
//              - sys_clk_i (100 MHz) and clk_ref_i (200 MHz, IDELAYCTRL
//                reference) come from xlnx_clk_wiz; the MIG was generated
//                with "No Buffer" on both.
//              - The MIG owns ui_clk, which only exists once its MMCM has
//                locked. The clock converter's master side and the MIG AXI
//                slave are held in reset until ui_clk_sync_rst is released.
//              - init_calib_complete goes high only after the controller has
//                trained against the memory; until then AXI requests stall.
//                It is brought out so calibration is visible on the board.

`include "simplyv_axi.svh"
`include "simplyv_ddr3.svh"

module ddr3_channel_wrapper # (
    parameter int unsigned    ENABLE_CACHE      = 0,
    parameter int unsigned    LOCAL_DATA_WIDTH  = 32,
    parameter int unsigned    LOCAL_ADDR_WIDTH  = 32,
    parameter int unsigned    LOCAL_ID_WIDTH    = 5
) (
    // SoC clock and reset (main clock domain)
    input logic clock_i,
    input logic reset_ni,

    // MIG system clock (100 MHz) and IDELAYCTRL reference clock (200 MHz)
    input logic sys_clk_i,
    input logic clk_ref_i,

    // DDR3 channel interface (to PHYs)
    `DEFINE_DDR3_PORTS,

    // High once the controller has trained against the memory
    output logic init_calib_complete_o,

    // AXI4 Slave interface
    `DEFINE_AXI_SLAVE_PORTS(s, LOCAL_DATA_WIDTH, LOCAL_ADDR_WIDTH, LOCAL_ID_WIDTH)
);

    // DDR3 local parameters
    localparam DDR3_CHANNEL_ADDRESS_WIDTH = 28; // 256 MiB
    localparam DDR3_CHANNEL_DATA_WIDTH    = 128;

    // MIG-side clock and reset
    logic ui_clk;
    logic ui_clk_sync_rst;
    logic mmcm_locked;
    logic ui_rstn = 1'b0;

    // Registered in ui_clk, as in the MIG example design
    always @(posedge ui_clk) begin
        ui_rstn <= ~ui_clk_sync_rst;
    end

    // AXI bus from the cache/dwidth converter to the clock converter
    `DECLARE_AXI_BUS(to_clk_conv, DDR3_CHANNEL_DATA_WIDTH, LOCAL_ADDR_WIDTH, LOCAL_ID_WIDTH)

    // AXI bus from the clock converter to the MIG
    `DECLARE_AXI_BUS(clk_conv_to_mig, DDR3_CHANNEL_DATA_WIDTH, LOCAL_ADDR_WIDTH, LOCAL_ID_WIDTH)

    generate
    if (ENABLE_CACHE == 1) begin : with_cache

        // Tie-off
        logic  [31 : 0] s_axi_awuser;
        logic  [31 : 0] s_axi_aruser;
        assign s_axi_awuser = '0;
        assign s_axi_aruser = '0;

        // The cache master has no region signals
        assign to_clk_conv_axi_awregion = '0;
        assign to_clk_conv_axi_arregion = '0;

        // AxCACHE: the System Cache only allocates for modifiable transactions
        // and passes everything else through uncached. The CV32E40P AXI bridge
        // (custom_axi_from_mem) presents AxCACHE = 0000 (device, non-bufferable),
        // so as-is nothing would ever be cached. DDR3 is plain memory with no side
        // effects, and every master reaches it through this one cache, so mark
        // all accesses write-back, read- and write-allocate.
        localparam logic [3:0] DDR3_AXCACHE = 4'b1111;

        xlnx_system_cache_ddr3ch0 xlnx_system_cache_ddr3ch0_u (
            .ACLK               ( clock_i                 ),
            .ARESETN            ( reset_ni                ),
            .Initializing       ( /* empty */             ),
            .S0_AXI_GEN_AWID     ( s_axi_awid              ),
            .S0_AXI_GEN_AWADDR   ( s_axi_awaddr            ),
            .S0_AXI_GEN_AWLEN    ( s_axi_awlen             ),
            .S0_AXI_GEN_AWSIZE   ( s_axi_awsize            ),
            .S0_AXI_GEN_AWBURST  ( s_axi_awburst           ),
            .S0_AXI_GEN_AWLOCK   ( s_axi_awlock            ),
            .S0_AXI_GEN_AWCACHE  ( DDR3_AXCACHE            ),
            .S0_AXI_GEN_AWPROT   ( s_axi_awprot            ),
            .S0_AXI_GEN_AWQOS    ( s_axi_awqos             ),
            .S0_AXI_GEN_AWVALID  ( s_axi_awvalid           ),
            .S0_AXI_GEN_AWREADY  ( s_axi_awready           ),
            .S0_AXI_GEN_AWUSER   ( s_axi_awuser            ),
            .S0_AXI_GEN_WDATA    ( s_axi_wdata             ),
            .S0_AXI_GEN_WSTRB    ( s_axi_wstrb             ),
            .S0_AXI_GEN_WLAST    ( s_axi_wlast             ),
            .S0_AXI_GEN_WVALID   ( s_axi_wvalid            ),
            .S0_AXI_GEN_WREADY   ( s_axi_wready            ),
            .S0_AXI_GEN_BRESP    ( s_axi_bresp             ),
            .S0_AXI_GEN_BID      ( s_axi_bid               ),
            .S0_AXI_GEN_BVALID   ( s_axi_bvalid            ),
            .S0_AXI_GEN_BREADY   ( s_axi_bready            ),
            .S0_AXI_GEN_ARID     ( s_axi_arid              ),
            .S0_AXI_GEN_ARADDR   ( s_axi_araddr            ),
            .S0_AXI_GEN_ARLEN    ( s_axi_arlen             ),
            .S0_AXI_GEN_ARSIZE   ( s_axi_arsize            ),
            .S0_AXI_GEN_ARBURST  ( s_axi_arburst           ),
            .S0_AXI_GEN_ARLOCK   ( s_axi_arlock            ),
            .S0_AXI_GEN_ARCACHE  ( DDR3_AXCACHE            ),
            .S0_AXI_GEN_ARPROT   ( s_axi_arprot            ),
            .S0_AXI_GEN_ARQOS    ( s_axi_arqos             ),
            .S0_AXI_GEN_ARVALID  ( s_axi_arvalid           ),
            .S0_AXI_GEN_ARREADY  ( s_axi_arready           ),
            .S0_AXI_GEN_ARUSER   ( s_axi_aruser            ),
            .S0_AXI_GEN_RID      ( s_axi_rid               ),
            .S0_AXI_GEN_RDATA    ( s_axi_rdata             ),
            .S0_AXI_GEN_RRESP    ( s_axi_rresp             ),
            .S0_AXI_GEN_RLAST    ( s_axi_rlast             ),
            .S0_AXI_GEN_RVALID   ( s_axi_rvalid            ),
            .S0_AXI_GEN_RREADY   ( s_axi_rready            ),
            .M0_AXI_AWID         ( to_clk_conv_axi_awid    ),
            .M0_AXI_AWADDR       ( to_clk_conv_axi_awaddr  ),
            .M0_AXI_AWLEN        ( to_clk_conv_axi_awlen   ),
            .M0_AXI_AWSIZE       ( to_clk_conv_axi_awsize  ),
            .M0_AXI_AWBURST      ( to_clk_conv_axi_awburst ),
            .M0_AXI_AWLOCK       ( to_clk_conv_axi_awlock  ),
            .M0_AXI_AWCACHE      ( to_clk_conv_axi_awcache ),
            .M0_AXI_AWPROT       ( to_clk_conv_axi_awprot  ),
            .M0_AXI_AWQOS        ( to_clk_conv_axi_awqos   ),
            .M0_AXI_AWVALID      ( to_clk_conv_axi_awvalid ),
            .M0_AXI_AWREADY      ( to_clk_conv_axi_awready ),
            .M0_AXI_WDATA        ( to_clk_conv_axi_wdata   ),
            .M0_AXI_WSTRB        ( to_clk_conv_axi_wstrb   ),
            .M0_AXI_WLAST        ( to_clk_conv_axi_wlast   ),
            .M0_AXI_WVALID       ( to_clk_conv_axi_wvalid  ),
            .M0_AXI_WREADY       ( to_clk_conv_axi_wready  ),
            .M0_AXI_BRESP        ( to_clk_conv_axi_bresp   ),
            .M0_AXI_BID          ( to_clk_conv_axi_bid     ),
            .M0_AXI_BVALID       ( to_clk_conv_axi_bvalid  ),
            .M0_AXI_BREADY       ( to_clk_conv_axi_bready  ),
            .M0_AXI_ARID         ( to_clk_conv_axi_arid    ),
            .M0_AXI_ARADDR       ( to_clk_conv_axi_araddr  ),
            .M0_AXI_ARLEN        ( to_clk_conv_axi_arlen   ),
            .M0_AXI_ARSIZE       ( to_clk_conv_axi_arsize  ),
            .M0_AXI_ARBURST      ( to_clk_conv_axi_arburst ),
            .M0_AXI_ARLOCK       ( to_clk_conv_axi_arlock  ),
            .M0_AXI_ARCACHE      ( to_clk_conv_axi_arcache ),
            .M0_AXI_ARPROT       ( to_clk_conv_axi_arprot  ),
            .M0_AXI_ARQOS        ( to_clk_conv_axi_arqos   ),
            .M0_AXI_ARVALID      ( to_clk_conv_axi_arvalid ),
            .M0_AXI_ARREADY      ( to_clk_conv_axi_arready ),
            .M0_AXI_RID          ( to_clk_conv_axi_rid     ),
            .M0_AXI_RDATA        ( to_clk_conv_axi_rdata   ),
            .M0_AXI_RRESP        ( to_clk_conv_axi_rresp   ),
            .M0_AXI_RLAST        ( to_clk_conv_axi_rlast   ),
            .M0_AXI_RVALID       ( to_clk_conv_axi_rvalid  ),
            .M0_AXI_RREADY       ( to_clk_conv_axi_rready  )
        );

    end else begin : no_cache

        // Dwidth converter master ID signals assigned to 0
        // Since the AXI data width converter has a reordering depth of 1 it doesn't have ID in its master ports
        assign to_clk_conv_axi_awid     = '0;
        assign to_clk_conv_axi_arid     = '0;
        assign to_clk_conv_axi_awregion = '0;
        assign to_clk_conv_axi_arregion = '0;

        // AXI dwidth converter from MBUS_DATA_WIDTH to 128 bit (AXI user interface DDR3 data width)
        xlnx_axi_dwidth_to128_converter axi_dwidth_conv_u (
            .s_axi_aclk     ( clock_i        ),
            .s_axi_aresetn  ( reset_ni       ),

            // Slave
            .s_axi_awid     ( s_axi_awid     ),
            .s_axi_awaddr   ( s_axi_awaddr   ),
            .s_axi_awlen    ( s_axi_awlen    ),
            .s_axi_awsize   ( s_axi_awsize   ),
            .s_axi_awburst  ( s_axi_awburst  ),
            .s_axi_awvalid  ( s_axi_awvalid  ),
            .s_axi_awready  ( s_axi_awready  ),
            .s_axi_wdata    ( s_axi_wdata    ),
            .s_axi_wstrb    ( s_axi_wstrb    ),
            .s_axi_wlast    ( s_axi_wlast    ),
            .s_axi_wvalid   ( s_axi_wvalid   ),
            .s_axi_wready   ( s_axi_wready   ),
            .s_axi_bid      ( s_axi_bid      ),
            .s_axi_bresp    ( s_axi_bresp    ),
            .s_axi_bvalid   ( s_axi_bvalid   ),
            .s_axi_bready   ( s_axi_bready   ),
            .s_axi_arid     ( s_axi_arid     ),
            .s_axi_araddr   ( s_axi_araddr   ),
            .s_axi_arlen    ( s_axi_arlen    ),
            .s_axi_arsize   ( s_axi_arsize   ),
            .s_axi_arburst  ( s_axi_arburst  ),
            .s_axi_arvalid  ( s_axi_arvalid  ),
            .s_axi_arready  ( s_axi_arready  ),
            .s_axi_rid      ( s_axi_rid      ),
            .s_axi_rdata    ( s_axi_rdata    ),
            .s_axi_rresp    ( s_axi_rresp    ),
            .s_axi_rlast    ( s_axi_rlast    ),
            .s_axi_rvalid   ( s_axi_rvalid   ),
            .s_axi_rready   ( s_axi_rready   ),
            .s_axi_awlock   ( s_axi_awlock   ),
            .s_axi_awcache  ( s_axi_awcache  ),
            .s_axi_awprot   ( s_axi_awprot   ),
            .s_axi_awqos    ( s_axi_awqos    ),
            .s_axi_awregion ( s_axi_awregion ),
            .s_axi_arlock   ( s_axi_arlock   ),
            .s_axi_arcache  ( s_axi_arcache  ),
            .s_axi_arprot   ( s_axi_arprot   ),
            .s_axi_arqos    ( s_axi_arqos    ),
            .s_axi_arregion ( s_axi_arregion ),

            // Master to Clock Converter
            .m_axi_awaddr   ( to_clk_conv_axi_awaddr  ),
            .m_axi_awlen    ( to_clk_conv_axi_awlen   ),
            .m_axi_awsize   ( to_clk_conv_axi_awsize  ),
            .m_axi_awburst  ( to_clk_conv_axi_awburst ),
            .m_axi_awlock   ( to_clk_conv_axi_awlock  ),
            .m_axi_awcache  ( to_clk_conv_axi_awcache ),
            .m_axi_awprot   ( to_clk_conv_axi_awprot  ),
            .m_axi_awqos    ( to_clk_conv_axi_awqos   ),
            .m_axi_awvalid  ( to_clk_conv_axi_awvalid ),
            .m_axi_awready  ( to_clk_conv_axi_awready ),
            .m_axi_wdata    ( to_clk_conv_axi_wdata   ),
            .m_axi_wstrb    ( to_clk_conv_axi_wstrb   ),
            .m_axi_wlast    ( to_clk_conv_axi_wlast   ),
            .m_axi_wvalid   ( to_clk_conv_axi_wvalid  ),
            .m_axi_wready   ( to_clk_conv_axi_wready  ),
            .m_axi_bresp    ( to_clk_conv_axi_bresp   ),
            .m_axi_bvalid   ( to_clk_conv_axi_bvalid  ),
            .m_axi_bready   ( to_clk_conv_axi_bready  ),
            .m_axi_araddr   ( to_clk_conv_axi_araddr  ),
            .m_axi_arlen    ( to_clk_conv_axi_arlen   ),
            .m_axi_arsize   ( to_clk_conv_axi_arsize  ),
            .m_axi_arburst  ( to_clk_conv_axi_arburst ),
            .m_axi_arlock   ( to_clk_conv_axi_arlock  ),
            .m_axi_arcache  ( to_clk_conv_axi_arcache ),
            .m_axi_arprot   ( to_clk_conv_axi_arprot  ),
            .m_axi_arqos    ( to_clk_conv_axi_arqos   ),
            .m_axi_arvalid  ( to_clk_conv_axi_arvalid ),
            .m_axi_arready  ( to_clk_conv_axi_arready ),
            .m_axi_rdata    ( to_clk_conv_axi_rdata   ),
            .m_axi_rresp    ( to_clk_conv_axi_rresp   ),
            .m_axi_rlast    ( to_clk_conv_axi_rlast   ),
            .m_axi_rvalid   ( to_clk_conv_axi_rvalid  ),
            .m_axi_rready   ( to_clk_conv_axi_rready  )
        );
    end
    endgenerate

    // AXI Clock converter from the main clock domain to ui_clk - the data width is 128 bit
    axi_clock_converter_wrapper # (
        .LOCAL_DATA_WIDTH   ( DDR3_CHANNEL_DATA_WIDTH ),
        .LOCAL_ADDR_WIDTH   ( LOCAL_ADDR_WIDTH        ),
        .LOCAL_ID_WIDTH     ( LOCAL_ID_WIDTH          )
    ) axi_clk_conv_u (

        .s_axi_aclk     ( clock_i        ),
        .s_axi_aresetn  ( reset_ni       ),

        .m_axi_aclk     ( ui_clk         ),
        .m_axi_aresetn  ( ui_rstn        ),
        // Slave from Cache or Dwidth Converter
        .s_axi_awid     ( to_clk_conv_axi_awid     ),
        .s_axi_awaddr   ( to_clk_conv_axi_awaddr   ),
        .s_axi_awlen    ( to_clk_conv_axi_awlen    ),
        .s_axi_awsize   ( to_clk_conv_axi_awsize   ),
        .s_axi_awburst  ( to_clk_conv_axi_awburst  ),
        .s_axi_awlock   ( to_clk_conv_axi_awlock   ),
        .s_axi_awcache  ( to_clk_conv_axi_awcache  ),
        .s_axi_awprot   ( to_clk_conv_axi_awprot   ),
        .s_axi_awqos    ( to_clk_conv_axi_awqos    ),
        .s_axi_awvalid  ( to_clk_conv_axi_awvalid  ),
        .s_axi_awready  ( to_clk_conv_axi_awready  ),
        .s_axi_awregion ( to_clk_conv_axi_awregion ),
        .s_axi_wdata    ( to_clk_conv_axi_wdata    ),
        .s_axi_wstrb    ( to_clk_conv_axi_wstrb    ),
        .s_axi_wlast    ( to_clk_conv_axi_wlast    ),
        .s_axi_wvalid   ( to_clk_conv_axi_wvalid   ),
        .s_axi_wready   ( to_clk_conv_axi_wready   ),
        .s_axi_bid      ( to_clk_conv_axi_bid      ),
        .s_axi_bresp    ( to_clk_conv_axi_bresp    ),
        .s_axi_bvalid   ( to_clk_conv_axi_bvalid   ),
        .s_axi_bready   ( to_clk_conv_axi_bready   ),
        .s_axi_arid     ( to_clk_conv_axi_arid     ),
        .s_axi_araddr   ( to_clk_conv_axi_araddr   ),
        .s_axi_arlen    ( to_clk_conv_axi_arlen    ),
        .s_axi_arsize   ( to_clk_conv_axi_arsize   ),
        .s_axi_arburst  ( to_clk_conv_axi_arburst  ),
        .s_axi_arlock   ( to_clk_conv_axi_arlock   ),
        .s_axi_arregion ( to_clk_conv_axi_arregion ),
        .s_axi_arcache  ( to_clk_conv_axi_arcache  ),
        .s_axi_arprot   ( to_clk_conv_axi_arprot   ),
        .s_axi_arqos    ( to_clk_conv_axi_arqos    ),
        .s_axi_arvalid  ( to_clk_conv_axi_arvalid  ),
        .s_axi_arready  ( to_clk_conv_axi_arready  ),
        .s_axi_rid      ( to_clk_conv_axi_rid      ),
        .s_axi_rdata    ( to_clk_conv_axi_rdata    ),
        .s_axi_rresp    ( to_clk_conv_axi_rresp    ),
        .s_axi_rlast    ( to_clk_conv_axi_rlast    ),
        .s_axi_rvalid   ( to_clk_conv_axi_rvalid   ),
        .s_axi_rready   ( to_clk_conv_axi_rready   ),
        // Master to MIG
        .m_axi_awid     ( clk_conv_to_mig_axi_awid      ),
        .m_axi_awaddr   ( clk_conv_to_mig_axi_awaddr    ),
        .m_axi_awlen    ( clk_conv_to_mig_axi_awlen     ),
        .m_axi_awsize   ( clk_conv_to_mig_axi_awsize    ),
        .m_axi_awburst  ( clk_conv_to_mig_axi_awburst   ),
        .m_axi_awlock   ( clk_conv_to_mig_axi_awlock    ),
        .m_axi_awcache  ( clk_conv_to_mig_axi_awcache   ),
        .m_axi_awprot   ( clk_conv_to_mig_axi_awprot    ),
        .m_axi_awregion ( clk_conv_to_mig_axi_awregion  ),
        .m_axi_awqos    ( clk_conv_to_mig_axi_awqos     ),
        .m_axi_awvalid  ( clk_conv_to_mig_axi_awvalid   ),
        .m_axi_awready  ( clk_conv_to_mig_axi_awready   ),
        .m_axi_wdata    ( clk_conv_to_mig_axi_wdata     ),
        .m_axi_wstrb    ( clk_conv_to_mig_axi_wstrb     ),
        .m_axi_wlast    ( clk_conv_to_mig_axi_wlast     ),
        .m_axi_wvalid   ( clk_conv_to_mig_axi_wvalid    ),
        .m_axi_wready   ( clk_conv_to_mig_axi_wready    ),
        .m_axi_bid      ( clk_conv_to_mig_axi_bid       ),
        .m_axi_bresp    ( clk_conv_to_mig_axi_bresp     ),
        .m_axi_bvalid   ( clk_conv_to_mig_axi_bvalid    ),
        .m_axi_bready   ( clk_conv_to_mig_axi_bready    ),
        .m_axi_arid     ( clk_conv_to_mig_axi_arid      ),
        .m_axi_araddr   ( clk_conv_to_mig_axi_araddr    ),
        .m_axi_arlen    ( clk_conv_to_mig_axi_arlen     ),
        .m_axi_arsize   ( clk_conv_to_mig_axi_arsize    ),
        .m_axi_arburst  ( clk_conv_to_mig_axi_arburst   ),
        .m_axi_arlock   ( clk_conv_to_mig_axi_arlock    ),
        .m_axi_arcache  ( clk_conv_to_mig_axi_arcache   ),
        .m_axi_arprot   ( clk_conv_to_mig_axi_arprot    ),
        .m_axi_arregion ( clk_conv_to_mig_axi_arregion  ),
        .m_axi_arqos    ( clk_conv_to_mig_axi_arqos     ),
        .m_axi_arvalid  ( clk_conv_to_mig_axi_arvalid   ),
        .m_axi_arready  ( clk_conv_to_mig_axi_arready   ),
        .m_axi_rid      ( clk_conv_to_mig_axi_rid       ),
        .m_axi_rdata    ( clk_conv_to_mig_axi_rdata     ),
        .m_axi_rresp    ( clk_conv_to_mig_axi_rresp     ),
        .m_axi_rlast    ( clk_conv_to_mig_axi_rlast     ),
        .m_axi_rvalid   ( clk_conv_to_mig_axi_rvalid    ),
        .m_axi_rready   ( clk_conv_to_mig_axi_rready    )
    );

    xlnx_ddr3_mig ddr3_mig_u (
        // DDR3 interface - to the physical memory
        .ddr3_addr           ( ddr3_addr    ),
        .ddr3_ba             ( ddr3_ba      ),
        .ddr3_ras_n          ( ddr3_ras_n   ),
        .ddr3_cas_n          ( ddr3_cas_n   ),
        .ddr3_we_n           ( ddr3_we_n    ),
        .ddr3_reset_n        ( ddr3_reset_n ),
        .ddr3_ck_p           ( ddr3_ck_p    ),
        .ddr3_ck_n           ( ddr3_ck_n    ),
        .ddr3_cke            ( ddr3_cke     ),
        .ddr3_cs_n           ( ddr3_cs_n    ),
        .ddr3_dm             ( ddr3_dm      ),
        .ddr3_odt            ( ddr3_odt     ),
        .ddr3_dq             ( ddr3_dq      ),
        .ddr3_dqs_p          ( ddr3_dqs_p   ),
        .ddr3_dqs_n          ( ddr3_dqs_n   ),

        // Clocking and reset
        .sys_clk_i           ( sys_clk_i             ),
        .clk_ref_i           ( clk_ref_i             ),
        .sys_rst             ( reset_ni              ), // ACTIVE LOW per mig.prj
        .ui_clk              ( ui_clk                ),
        .ui_clk_sync_rst     ( ui_clk_sync_rst       ),
        .ui_addn_clk_0       ( /* empty */           ),
        .ui_addn_clk_1       ( /* empty */           ),
        .ui_addn_clk_2       ( /* empty */           ),
        .ui_addn_clk_3       ( /* empty */           ),
        .ui_addn_clk_4       ( /* empty */           ),
        .mmcm_locked         ( mmcm_locked           ),
        .aresetn             ( ui_rstn               ),
        .init_calib_complete ( init_calib_complete_o ),
        .device_temp         ( /* empty */           ),

        // Unused controller request ports
        .app_sr_req          ( 1'b0 ),
        .app_ref_req         ( 1'b0 ),
        .app_zq_req          ( 1'b0 ),
        .app_sr_active       (      ),
        .app_ref_ack         (      ),
        .app_zq_ack          (      ),

        // AXI4 interface, on ui_clk. The crossbar has already decoded the
        // range, so only the offset within the 256 MiB is kept.
        .s_axi_awid          ( clk_conv_to_mig_axi_awid    ),
        .s_axi_awaddr        ( clk_conv_to_mig_axi_awaddr[DDR3_CHANNEL_ADDRESS_WIDTH-1:0] ),
        .s_axi_awlen         ( clk_conv_to_mig_axi_awlen   ),
        .s_axi_awsize        ( clk_conv_to_mig_axi_awsize  ),
        .s_axi_awburst       ( clk_conv_to_mig_axi_awburst ),
        .s_axi_awlock        ( clk_conv_to_mig_axi_awlock  ),
        .s_axi_awcache       ( clk_conv_to_mig_axi_awcache ),
        .s_axi_awprot        ( clk_conv_to_mig_axi_awprot  ),
        .s_axi_awqos         ( clk_conv_to_mig_axi_awqos   ),
        .s_axi_awvalid       ( clk_conv_to_mig_axi_awvalid ),
        .s_axi_awready       ( clk_conv_to_mig_axi_awready ),
        .s_axi_wdata         ( clk_conv_to_mig_axi_wdata   ),
        .s_axi_wstrb         ( clk_conv_to_mig_axi_wstrb   ),
        .s_axi_wlast         ( clk_conv_to_mig_axi_wlast   ),
        .s_axi_wvalid        ( clk_conv_to_mig_axi_wvalid  ),
        .s_axi_wready        ( clk_conv_to_mig_axi_wready  ),
        .s_axi_bready        ( clk_conv_to_mig_axi_bready  ),
        .s_axi_bid           ( clk_conv_to_mig_axi_bid     ),
        .s_axi_bresp         ( clk_conv_to_mig_axi_bresp   ),
        .s_axi_bvalid        ( clk_conv_to_mig_axi_bvalid  ),
        .s_axi_arid          ( clk_conv_to_mig_axi_arid    ),
        .s_axi_araddr        ( clk_conv_to_mig_axi_araddr[DDR3_CHANNEL_ADDRESS_WIDTH-1:0] ),
        .s_axi_arlen         ( clk_conv_to_mig_axi_arlen   ),
        .s_axi_arsize        ( clk_conv_to_mig_axi_arsize  ),
        .s_axi_arburst       ( clk_conv_to_mig_axi_arburst ),
        .s_axi_arlock        ( clk_conv_to_mig_axi_arlock  ),
        .s_axi_arcache       ( clk_conv_to_mig_axi_arcache ),
        .s_axi_arprot        ( clk_conv_to_mig_axi_arprot  ),
        .s_axi_arqos         ( clk_conv_to_mig_axi_arqos   ),
        .s_axi_arvalid       ( clk_conv_to_mig_axi_arvalid ),
        .s_axi_arready       ( clk_conv_to_mig_axi_arready ),
        .s_axi_rready        ( clk_conv_to_mig_axi_rready  ),
        .s_axi_rlast         ( clk_conv_to_mig_axi_rlast   ),
        .s_axi_rvalid        ( clk_conv_to_mig_axi_rvalid  ),
        .s_axi_rresp         ( clk_conv_to_mig_axi_rresp   ),
        .s_axi_rid           ( clk_conv_to_mig_axi_rid     ),
        .s_axi_rdata         ( clk_conv_to_mig_axi_rdata   )
    );

endmodule
