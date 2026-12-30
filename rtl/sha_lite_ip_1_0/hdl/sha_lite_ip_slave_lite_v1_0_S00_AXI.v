`timescale 1 ns / 1 ps

module sha_lite_ip_slave_lite_v1_0_S00_AXI #
(
    // Users to add parameters here

    // User parameters ends
    // Do not modify the parameters beyond this line

    // Width of S_AXI data bus
    parameter integer C_S_AXI_DATA_WIDTH    = 32,
    // Width of S_AXI address bus
    parameter integer C_S_AXI_ADDR_WIDTH    = 7
)
(
    // Users to add ports here

    // User ports ends
    // Do not modify the ports beyond this line

    // Global Clock Signal
    input wire  S_AXI_ACLK,
    // Global Reset Signal. This Signal is Active LOW
    input wire  S_AXI_ARESETN,
    // Write address (issued by master, acceped by Slave)
    input wire [C_S_AXI_ADDR_WIDTH-1 : 0] S_AXI_AWADDR,
    // Write channel Protection type. This signal indicates the
            // privilege and security level of the transaction, and whether
            // the transaction is a data access or an instruction access.
    input wire [2 : 0] S_AXI_AWPROT,
    // Write address valid. This signal indicates that the master signaling
            // valid write address and control information.
    input wire  S_AXI_AWVALID,
    // Write address ready. This signal indicates that the slave is ready
            // to accept an address and associated control signals.
    output wire  S_AXI_AWREADY,
    // Write data (issued by master, acceped by Slave)
    input wire [C_S_AXI_DATA_WIDTH-1 : 0] S_AXI_WDATA,
    // Write strobes. This signal indicates which byte lanes hold
            // valid data. There is one write strobe bit for each eight
            // bits of the write data bus.
    input wire [(C_S_AXI_DATA_WIDTH/8)-1 : 0] S_AXI_WSTRB,
    // Write valid. This signal indicates that valid write
            // data and strobes are available.
    input wire  S_AXI_WVALID,
    // Write ready. This signal indicates that the slave
            // can accept the write data.
    output wire  S_AXI_WREADY,
    // Write response. This signal indicates the status
            // of the write transaction.
    output wire [1 : 0] S_AXI_BRESP,
    // Write response valid. This signal indicates that the channel
            // is signaling a valid write response.
    output wire  S_AXI_BVALID,
    // Response ready. This signal indicates that the master
            // can accept a write response.
    input wire  S_AXI_BREADY,
    // Read address (issued by master, acceped by Slave)
    input wire [C_S_AXI_ADDR_WIDTH-1 : 0] S_AXI_ARADDR,
    // Protection type. This signal indicates the privilege
            // and security level of the transaction, and whether the
            // transaction is a data access or an instruction access.
    input wire [2 : 0] S_AXI_ARPROT,
    // Read address valid. This signal indicates that the channel
            // is signaling valid read address and control information.
    input wire  S_AXI_ARVALID,
    // Read address ready. This signal indicates that the slave is
            // ready to accept an address and associated control signals.
    output wire  S_AXI_ARREADY,
    // Read data (issued by slave)
    output wire [C_S_AXI_DATA_WIDTH-1 : 0] S_AXI_RDATA,
    // Read response. This signal indicates the status of the
            // read transfer.
    output wire [1 : 0] S_AXI_RRESP,
    // Read valid. This signal indicates that the channel is
            // signaling the required read data.
    output wire  S_AXI_RVALID,
    // Read ready. This signal indicates that the master can
            // accept the read data and response information.
    input wire  S_AXI_RREADY
);

    // 32-bit AXI4-Lite, byte offsets. Software supplies padded 512-bit blocks.
    // CTRL[0] START submits the first block; CTRL[1] NEXT submits a continuation.
    // Set exactly one command bit. CTRL[2] MORE is sampled with the command.
    //   0x01: single block         0x05: first of several blocks
    //   0x06: intermediate block   0x02: final continuation
    // STATUS[0] BUSY covers the entire message. STATUS[1] DONE is sticky
    // until the next START. STATUS[2] NEXT_READY permits refilling BLOCK and
    // issuing NEXT during an active message. Writes outside their window
    // have no effect. HASH holds the most recently completed digest.
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_CTRL        = 7'h00;
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_STATUS      = 7'h04;
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_BLOCK_FIRST = 7'h10;
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_BLOCK_LAST  = 7'h4C;
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_HASH_FIRST  = 7'h50;
    localparam [C_S_AXI_ADDR_WIDTH-1:0] ADDR_HASH_LAST   = 7'h6C;

    reg [C_S_AXI_ADDR_WIDTH-1:0] write_address;
    reg [C_S_AXI_DATA_WIDTH-1:0] write_data;
    reg [C_S_AXI_DATA_WIDTH/8-1:0] write_strobe;
    reg write_address_pending;
    reg write_data_pending;
    reg write_response_valid;
    reg [C_S_AXI_DATA_WIDTH-1:0] read_data;
    reg read_response_valid;

    reg [31:0] block_words [0:15];
    reg [255:0] digest_latched;
    reg core_start;
    reg core_block_valid;
    reg core_last_block;
    reg sha_busy;
    reg sha_done;

    wire [511:0] core_block;
    wire [255:0] core_digest;
    wire core_block_ready;
    wire core_done;

    wire write_commit = write_address_pending && write_data_pending;
    // In WAIT_FIRST the first block is already pending. In WAIT_NEXT the
    // core holds ready high until software submits the next complete block.
    wire next_ready = sha_busy && core_block_ready && !core_block_valid;
    wire write_control = write_commit && (write_address == ADDR_CTRL) && write_strobe[0];
    wire start_request = write_control && (write_data[1:0] == 2'b01) && !sha_busy;
    wire next_request  = write_control && (write_data[1:0] == 2'b10) && next_ready;
    wire write_block = write_commit && (!sha_busy || next_ready) &&
                       (write_address >= ADDR_BLOCK_FIRST) &&
                       (write_address <= ADDR_BLOCK_LAST) &&
                       (write_address[1:0] == 2'b00);
    wire read_block = (S_AXI_ARADDR >= ADDR_BLOCK_FIRST) &&
                      (S_AXI_ARADDR <= ADDR_BLOCK_LAST) &&
                      (S_AXI_ARADDR[1:0] == 2'b00);
    wire read_hash = (S_AXI_ARADDR >= ADDR_HASH_FIRST) &&
                     (S_AXI_ARADDR <= ADDR_HASH_LAST) &&
                     (S_AXI_ARADDR[1:0] == 2'b00);

    wire [3:0] write_block_index = write_address[5:2] - ADDR_BLOCK_FIRST[5:2];
    wire [3:0] read_block_index = S_AXI_ARADDR[5:2] - ADDR_BLOCK_FIRST[5:2];
    wire [2:0] read_hash_index = S_AXI_ARADDR[4:2] - ADDR_HASH_FIRST[4:2];

    assign S_AXI_AWREADY = S_AXI_ARESETN && !write_address_pending && !write_response_valid;
    assign S_AXI_WREADY  = S_AXI_ARESETN && !write_data_pending && !write_response_valid;
    assign S_AXI_BVALID  = write_response_valid;
    assign S_AXI_BRESP   = 2'b00;
    assign S_AXI_ARREADY = S_AXI_ARESETN && !read_response_valid;
    assign S_AXI_RVALID  = read_response_valid;
    assign S_AXI_RDATA   = read_data;
    assign S_AXI_RRESP   = 2'b00;

    // AW and W can arrive in either order. Complete each write once.
    always @(posedge S_AXI_ACLK) begin
        if (!S_AXI_ARESETN) begin
            write_address         <= 0;
            write_data            <= 0;
            write_strobe          <= 0;
            write_address_pending <= 1'b0;
            write_data_pending    <= 1'b0;
            write_response_valid  <= 1'b0;
        end else begin
            if (S_AXI_AWVALID && S_AXI_AWREADY) begin
                write_address         <= S_AXI_AWADDR;
                write_address_pending <= 1'b1;
            end

            if (S_AXI_WVALID && S_AXI_WREADY) begin
                write_data         <= S_AXI_WDATA;
                write_strobe       <= S_AXI_WSTRB;
                write_data_pending <= 1'b1;
            end

            if (write_commit) begin
                write_address_pending <= 1'b0;
                write_data_pending    <= 1'b0;
                write_response_valid  <= 1'b1;
            end else if (write_response_valid && S_AXI_BREADY) begin
                write_response_valid <= 1'b0;
            end
        end
    end

    // Capture a read value when AR handshakes, then hold it until R handshakes.
    always @(posedge S_AXI_ACLK) begin
        if (!S_AXI_ARESETN) begin
            read_data           <= 0;
            read_response_valid <= 1'b0;
        end else if (S_AXI_ARVALID && S_AXI_ARREADY) begin
            read_response_valid <= 1'b1;
            if (S_AXI_ARADDR == ADDR_STATUS)
                read_data <= {29'b0, next_ready, sha_done, sha_busy};
            else if (read_block)
                read_data <= block_words[read_block_index];
            else if (read_hash)
                read_data <= digest_latched[255 - 32 * read_hash_index -: 32];
            else
                read_data <= 0;
        end else if (read_response_valid && S_AXI_RREADY) begin
            read_response_valid <= 1'b0;
        end
    end

    integer word_index;
    integer byte_index;
    always @(posedge S_AXI_ACLK) begin
        if (!S_AXI_ARESETN) begin
            for (word_index = 0; word_index < 16; word_index = word_index + 1)
                block_words[word_index] <= 32'b0;
            digest_latched   <= 256'b0;
            core_start       <= 1'b0;
            core_block_valid <= 1'b0;
            core_last_block  <= 1'b0;
            sha_busy         <= 1'b0;
            sha_done         <= 1'b0;
        end else begin
            // Restart the core only for a new message, preserving its hash
            // state between blocks of the same message.
            core_start <= start_request;

            if (write_block) begin
                for (byte_index = 0; byte_index < 4; byte_index = byte_index + 1) begin
                    if (write_strobe[byte_index])
                        block_words[write_block_index][8 * byte_index +: 8] <=
                            write_data[8 * byte_index +: 8];
                end
            end

            if (start_request || next_request) begin
                core_last_block  <= !write_data[2];
                core_block_valid <= 1'b1;
            end else if (core_block_valid && core_block_ready) begin
                core_block_valid <= 1'b0;
            end

            if (start_request) begin
                sha_busy <= 1'b1;
                sha_done <= 1'b0;
            end else if (core_done) begin
                digest_latched <= core_digest;
                sha_busy       <= 1'b0;
                sha_done       <= 1'b1;
            end
        end
    end

    // BLOCK[0] contains message bytes 0 to 3, most significant byte first.
    genvar block_word;
    generate
        for (block_word = 0; block_word < 16; block_word = block_word + 1) begin : gen_block
            assign core_block[511 - 32 * block_word -: 32] = block_words[block_word];
        end
    endgenerate

    SHA256_Core u_sha256_core (
        .clk         (S_AXI_ACLK),
        .rst_n       (S_AXI_ARESETN),
        .start       (core_start),
        .block_valid (core_block_valid),
        .block_in    (core_block),
        .last_block  (core_last_block),
        .block_ready (core_block_ready),
        .busy        (),
        .done        (core_done),
        .digest      (core_digest)
    );
endmodule
