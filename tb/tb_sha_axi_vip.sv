`timescale 1ns/1ps

module tb_sha_axi_vip #(
    parameter bit REQUIRE_IP_TAG = 1'b0
);
    import axi_vip_pkg::*;
    import sha_axi_vip_bd_axi_vip_0_0_pkg::*;

    localparam logic [31:0] BASE    = 32'h44A00000;
    localparam logic [31:0] CTRL    = 32'h00;
    localparam logic [31:0] STATUS  = 32'h04;
    localparam logic [31:0] IP_TAG  = 32'h08;
    localparam logic [31:0] BLOCK0  = 32'h10;
    localparam logic [31:0] HASH0   = 32'h50;
    localparam logic [31:0] TAG     = 32'h53484102;

    bit clk = 1'b0;
    bit resetn = 1'b0;
    always #5 clk = ~clk;

    // Instantiate the Block Design directly, using the generated VIP package.
    sha_axi_vip_bd dut (.aclk(clk), .aresetn(resetn));
    sha_axi_vip_bd_axi_vip_0_0_mst_t master;

    task automatic write_reg(input logic [31:0] offset, input logic [31:0] data);
        xil_axi_resp_t response;
        master.AXI4LITE_WRITE_BURST(BASE + offset, 3'b000, data, response);
        if (response !== XIL_AXI_RESP_OKAY)
            $fatal(1, "AXI write %08h failed, BRESP=%b", BASE + offset, response);
    endtask

    task automatic read_reg(input logic [31:0] offset, output logic [31:0] data);
        xil_axi_resp_t response;
        xil_axi_data_beat beat;
        master.AXI4LITE_READ_BURST(BASE + offset, 3'b000, beat, response);
        if (response !== XIL_AXI_RESP_OKAY)
            $fatal(1, "AXI read %08h failed, RRESP=%b", BASE + offset, response);
        data = beat[31:0];
    endtask

    task automatic check_reg(input logic [31:0] offset, input logic [31:0] expected);
        logic [31:0] data;
        read_reg(offset, data);
        if (data !== expected)
            $fatal(1, "Register %08h expected %08h, got %08h", BASE + offset, expected, data);
    endtask

    task automatic check_register_map();
        logic [31:0] tag_read;
        check_reg(STATUS, 32'h0);
        read_reg(IP_TAG, tag_read);
        if (tag_read !== TAG && (REQUIRE_IP_TAG || tag_read !== 32'h0))
            $fatal(1, "Unexpected IP_TAG %08h", tag_read);
        $display("IP_TAG = %08h (53484102 for the tagged wrapper)", tag_read);

        for (int i = 0; i < 16; ++i) check_reg(BLOCK0 + 4*i, 32'h0);
        for (int i = 0; i < 8; ++i) check_reg(HASH0 + 4*i, 32'h0);
        for (int i = 0; i < 16; ++i) write_reg(BLOCK0 + 4*i, 32'hA5C30000 + i);
        for (int i = 15; i >= 0; --i) check_reg(BLOCK0 + 4*i, 32'hA5C30000 + i);

        write_reg(STATUS, 32'hFFFFFFFF);
        write_reg(HASH0, 32'hFFFFFFFF);
        write_reg(HASH0 + 28, 32'hFFFFFFFF);
        check_reg(STATUS, 32'h0);
        check_reg(HASH0, 32'h0);
        check_reg(HASH0 + 28, 32'h0);
        $display("PASS register map: 16 BLOCK words, reset and read-only STATUS/HASH");
    endtask

    task automatic wait_status(input logic [2:0] expected);
        logic [31:0] data;
        bit matched;
        matched = 1'b0;
        for (int poll = 0; (poll < 256) && !matched; ++poll) begin
            @(negedge clk);
            read_reg(STATUS, data);
            matched = (data[2:0] === expected);
            if (!matched && ((data[2:0] === 3'b010) || (data[2:0] === 3'b101)))
                $fatal(1, "STATUS expected %03b, got terminal state %03b", expected, data[2:0]);
        end
        if (!matched)
            $fatal(1, "Timeout waiting for STATUS %03b (last=%08h)", expected, data);
    endtask

    function automatic logic [7:0] padded_byte(
        input string msg, input int offset, input int total_bytes
    );
        logic [63:0] bit_length;
        bit_length = 64'(msg.len()) * 64'd8;
        if (offset < msg.len()) return msg[offset];
        if (offset == msg.len()) return 8'h80;
        if (offset >= total_bytes - 8)
            return 8'(bit_length >> (8 * (total_bytes - 1 - offset)));
        return 8'h00;
    endfunction

    task automatic check_hash(input string msg, input logic [255:0] expected_digest);
        int block_count;
        logic [31:0] word_data, command;
        block_count = (msg.len() + 72) / 64;

        for (int b = 0; b < block_count; ++b) begin
            if (b != 0) wait_status(3'b101);  // BUSY | NEXT_READY
            for (int word = 0; word < 16; ++word) begin
                for (int lane = 0; lane < 4; ++lane)
                    word_data[31 - 8*lane -: 8] =
                        padded_byte(msg, 64*b + 4*word + lane, 64*block_count);
                write_reg(BLOCK0 + 4*word, word_data);
            end
            command = (b == 0) ? 32'h01 : 32'h02;
            if (b + 1 < block_count) command |= 32'h04;
            write_reg(CTRL, command);
            $display("message=%0d bytes, block=%0d/%0d, CTRL=%02h",
                     msg.len(), b + 1, block_count, command[7:0]);
        end

        wait_status(3'b010);  // DONE
        for (int word = 0; word < 8; ++word)
            check_reg(HASH0 + 4*word, expected_digest[255 - 32*word -: 32]);
        check_reg(STATUS, 32'h02);  // DONE is sticky after HASH reads.
        $display("PASS %0d bytes / %0d blocks, digest=%064h",
                 msg.len(), block_count, expected_digest);
    endtask

    initial begin
        string message128;
        message128 = "";
        repeat (128) message128 = {message128, "a"};

        // Hold ARESETN low for 20 AXI clock cycles to meet the VIP check.
        repeat (20) @(negedge clk);
        resetn = 1'b1;
        master = new("SHA AXI4-Lite master", dut.axi_vip_0.inst.IF);
        master.start_master();
        repeat (4) @(negedge clk);

        check_register_map();
        check_hash("abc",
            256'hba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad);
        check_hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
            256'h248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1);
        check_hash(message128,
            256'h6836cf13bac400e9105071cd6af47084dfacad4e5e302c94bfed24e013afb73e);

        $display("AXI VIP REGISTER TEST PASS");
        $finish;
    end

    initial begin
        #1000000;
        $fatal(1, "AXI VIP test did not complete within 1 ms");
    end
endmodule
