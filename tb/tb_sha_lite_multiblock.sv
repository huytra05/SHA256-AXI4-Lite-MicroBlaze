`timescale 1ns/1ps

module tb_sha_lite_multiblock;
    bit clk = 0;
    always #5 clk = !clk;
    bit rst_n = 0;
    logic [6:0] awaddr = 0, araddr = 0;
    logic [31:0] wdata = 0;
    logic [3:0] wstrb = 0;
    bit awvalid, wvalid, bready, arvalid, rready;
    wire awready, wready, bvalid, arready, rvalid;
    wire [31:0] rdata;
    wire [1:0] bresp, rresp;
    int writes = 0;

    sha_lite_ip_slave_lite_v1_0_S00_AXI dut (
        .S_AXI_ACLK(clk), .S_AXI_ARESETN(rst_n),
        .S_AXI_AWADDR(awaddr), .S_AXI_AWPROT(3'b000),
        .S_AXI_AWVALID(awvalid), .S_AXI_AWREADY(awready),
        .S_AXI_WDATA(wdata), .S_AXI_WSTRB(wstrb),
        .S_AXI_WVALID(wvalid), .S_AXI_WREADY(wready),
        .S_AXI_BVALID(bvalid), .S_AXI_BREADY(bready), .S_AXI_BRESP(bresp),
        .S_AXI_ARADDR(araddr), .S_AXI_ARPROT(3'b000),
        .S_AXI_ARVALID(arvalid), .S_AXI_ARREADY(arready),
        .S_AXI_RDATA(rdata), .S_AXI_RVALID(rvalid), .S_AXI_RREADY(rready),
        .S_AXI_RRESP(rresp)
    );

    task automatic send_address(input logic [6:0] addr);
        @(negedge clk);
        awaddr = addr;
        awvalid = 1;
        do @(posedge clk); while (!awready);
        @(negedge clk);
        awvalid = 0;
    endtask

    task automatic send_data(input logic [31:0] data, input logic [3:0] strobe);
        @(negedge clk);
        wdata = data;
        wstrb = strobe;
        wvalid = 1;
        do @(posedge clk); while (!wready);
        @(negedge clk);
        wvalid = 0;
    endtask

    task automatic axi_write(input logic [6:0] addr, input logic [31:0] data,
                             input logic [3:0] strobe = 4'hf);
        case (writes % 3)
            0: begin send_address(addr); send_data(data, strobe); end
            1: begin send_data(data, strobe); send_address(addr); end
            2: fork send_address(addr); send_data(data, strobe); join
        endcase
        writes++;
        do @(posedge clk); while (!bvalid);
        repeat (2) @(negedge clk);
        if (bvalid !== 1'b1 || bresp !== 2'b00) $fatal(1, "AXI B response");
        bready = 1;
        @(negedge clk);
        bready = 0;
    endtask

    task automatic axi_read(input logic [6:0] addr, output logic [31:0] result);
        @(negedge clk);
        araddr = addr;
        arvalid = 1;
        do @(posedge clk); while (!arready);
        @(negedge clk);
        arvalid = 0;
        do @(posedge clk); while (!rvalid);
        result = rdata;
        repeat (2) @(negedge clk);
        if (rvalid !== 1'b1 || rresp !== 2'b00 || rdata !== result)
            $fatal(1, "AXI R response");
        rready = 1;
        @(negedge clk);
        rready = 0;
    endtask

    function automatic logic [7:0] padded_byte(
        input string msg, input int i, input int total
    );
        logic [63:0] bit_length;
        bit_length = msg.len();
        bit_length = bit_length << 3;
        if (i < msg.len()) return msg[i];
        if (i == msg.len()) return 8'h80;
        if (i >= total - 8) return bit_length >> (8 * (total - 1 - i));
        return 8'h00;
    endfunction

    task automatic hash_message(input string msg, input logic [255:0] expected);
        int count, base_index;
        logic [31:0] status, word_value, command;
        logic [255:0] result;
        count = (msg.len() + 9 + 63) / 64;
        for (int b = 0; b < count; b++) begin
            if (b > 0) begin
                do axi_read(7'h04, status); while (!status[2]);
                if (status[2:0] !== 3'b101) $fatal(1, "NEXT_READY status");
            end
            for (int w = 0; w < 16; w++) begin
                base_index = 64 * b + 4 * w;
                for (int lane = 0; lane < 4; lane++)
                    word_value[31 - 8*lane -: 8] = padded_byte(msg, base_index + lane, 64*count);
                axi_write(7'h10 + 4*w, word_value);
            end
            command = (b == 0) ? 32'h01 : 32'h02;
            if (b + 1 < count) command |= 32'h04;
            axi_write(7'h00, command);
            axi_read(7'h04, status);
            if (status[2:0] !== 3'b001) $fatal(1, "BUSY must follow submit");
            axi_write(7'h00, 32'h02);       
            axi_write(7'h10, 32'hdeadbeef); 
            axi_read(7'h10, word_value);
            for (int lane = 0; lane < 4; lane++)
                if (word_value[31 - 8*lane -: 8] !== padded_byte(msg,64*b+lane,64*count))
                    $fatal(1, "BLOCK write while unavailable");
        end
        do axi_read(7'h04, status); while (!status[1]);
        if (status[2:0] !== 3'b010) $fatal(1, "Final status");
        for (int w = 0; w < 8; w++) begin
            axi_read(7'h50 + 4*w, word_value);
            result[255 - 32*w -: 32] = word_value;
        end
        if (result !== expected) $fatal(1, "len=%0d digest=%h expected=%h", msg.len(), result, expected);
        $display("PASS length=%0d blocks=%0d digest=%h", msg.len(), count, result);
    endtask

    localparam logic [255:0] ABC =
        256'hba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad;

    initial begin
        logic [31:0] data;
        repeat (4) @(negedge clk);
        rst_n = 1;
        axi_write(7'h10, 32'h11223344);
        axi_write(7'h10, 32'hffeeddcc, 4'b0101);
        axi_read(7'h10, data);
        if (data !== 32'h11ee33cc) $fatal(1, "WSTRB byte lanes");
        axi_write(7'h00, 32'h01, 4'b1110);
        axi_read(7'h04, data);
        if (data !== 0) $fatal(1, "Masked START must not launch");

        hash_message("abc", ABC);
        hash_message("", 256'he3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855);
        hash_message(string'({55{8'h61}}), 256'h9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318);
        hash_message("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
                     256'h248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1);
        hash_message(string'({64{8'h61}}), 256'hffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb);
        hash_message(string'({128{8'h61}}), 256'h6836cf13bac400e9105071cd6af47084dfacad4e5e302c94bfed24e013afb73e);
        hash_message("abc", ABC);  
        $display("ALL PASS");
        $finish;
    end

    initial begin
        #1000000;
        $fatal(1, "Timeout waiting for AXI or SHA");
    end
endmodule
