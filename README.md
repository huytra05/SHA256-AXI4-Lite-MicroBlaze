# SHA-256 trên FPGA với AXI4-Lite và MicroBlaze

**Arty A7-35T** · **100 MHz** · **Vivado / Vitis 2025.2** · **IP v1.3**

MicroBlaze đệm thông điệp, ghi từng block 512 bit qua AXI4-Lite và đọc digest 256 bit. Lõi SHA-256 xử lý một vòng mỗi chu kỳ và giữ giá trị băm trung gian giữa các block. Kết quả kiểm thử được gửi về máy tính qua UART ở 115200 baud.

[Đọc báo cáo 79 trang](reports/BaoCao_sha256_ip.pdf) · [Tệp nạp sẵn](release/) · [Firmware](sw/main.c) · [Số liệu đo trên kit](results/benchmark.csv)

## 1. Kiến trúc hệ thống

`sha_soc` là thiết kế nạp lên FPGA, với top `sha_soc_wrapper`. Trong thiết kế mô phỏng `sha_axi_vip_bd`, AXI Verification IP đóng vai trò master để kiểm thử cùng IP SHA-256.

```mermaid
flowchart TD
    MB["MicroBlaze 11.0"] <-->|"LMB"| RAM["BRAM 64 KiB"]
    MB <-->|"AXI"| SC["AXI SmartConnect"]
    SC <-->|"AXI4-Lite 32 bit"| AXI["sha_lite_ip · S00_AXI"]
    SC <--> UART["AXI UART Lite"]
    AXI -->|"Block 512 bit"| CORE["SHA256_Core"]
    CORE -->|"Digest 256 bit"| AXI
    UART -->|"115200 8N1"| PC["Terminal"]
```

Với thông điệp 4.096 byte, hệ thống xử lý 65 block sau đệm trong **273,39 µs**, nhanh gấp **18,0 lần** bản C tối ưu trên cùng MicroBlaze. Phép đo tính cả đệm, truyền dữ liệu qua AXI, chờ IP và đọc digest. Xem Bảng 30 trong báo cáo.

## 2. Cấu trúc thư mục

| Thư mục | Nội dung |
|---|---|
| [`rtl/`](rtl/sha_lite_ip_1_0/) | IP gốc `sha_lite_ip` v1.3 rev. 3, gồm `component.xml`, 11 module SystemVerilog trong `src/`, 2 module Verilog trong `hdl/` và các tệp đóng gói |
| [`tb/`](tb/) | `tb_SHA256_Core.sv` kiểm tra lõi, `tb_sha_lite_multiblock.sv` kiểm tra wrapper, `tb_sha_axi_vip.sv` kiểm tra qua AXI VIP |
| [`constr/`](constr/) | `arty_a7_35t.xdc` tham chiếu chân clock, reset và USB-UART theo báo cáo I/O |
| [`vivado/`](vivado/) | Hai block design gốc, cấu hình XCI, `build_sha.tcl` và `sim.tcl` |
| [`vitis/`](vitis/) | Linker script `lscript.ld`, công cụ biên dịch `build_app.py` và nạp qua XSDB `run_sha.tcl` |
| [`sw/`](sw/) | `main.c` chạy 27 ca kiểm thử và `sha_bench.c` đo tốc độ của IP so với hai bản C |
| [`scripts/`](scripts/) | `check.py` kiểm tra IP, bộ nạp, vector và log UART. `capture.py` thu dữ liệu từ cổng nối tiếp |
| [`release/`](release/) | `sha_soc_wrapper.bit`, `sha_soc_wrapper.xsa`, `sha_soc_wrapper.mmi`, `sha_jtag_test.elf` và `SHA256SUMS.txt` |
| [`reports/`](reports/) | [Báo cáo đồ án](reports/BaoCao_sha256_ip.pdf) và các báo cáo Vivado về tài nguyên, timing, power, routing, I/O, DRC |
| [`data/`](data/) | `vectors.json` lưu thông điệp ở dạng hex và digest tham chiếu theo đúng thứ tự của firmware |
| [`results/`](results/) | Log XSim của wrapper và AXI VIP, log firmware trên mô hình phần mềm, bảng benchmark trên kit |

## 3. Chạy nhanh trên Arty A7-35T

Cắm một bo Arty A7-35T qua cổng USB PROG/UART. Mở terminal nối tiếp ở **115200 baud, 8 bit dữ liệu, không parity, 1 bit dừng**, tắt flow control. Chạy từ thư mục gốc repo trong môi trường AMD có `xsdb` và Python 3.9 trở lên.

```sh
python scripts/check.py
xsdb vitis/run_sha.tcl
```

Lệnh thứ hai nạp bitstream vào FPGA qua JTAG, tải ELF vào BRAM và cho MicroBlaze chạy một lượt. Cấu hình này mất khi ngắt nguồn. Kết quả được gửi qua UART. Không cần breakpoint hoặc Watch.

Khi hoàn tất thành công, hai dòng cuối phải là

```text
Blocks completed=161 | failed=0 | skipped=0
Result: PASS (27/27 passed)
```

Để lưu log, đóng terminal đang chiếm cổng COM rồi mở cửa sổ lệnh thứ nhất. Thay `COM11` bằng cổng thực tế.

```sh
python -m pip install pyserial
python scripts/capture.py COM11 build/uart.log
```

Khi thấy `UART open`, chạy `xsdb vitis/run_sha.tcl` ở cửa sổ thứ hai. Sau khi thu xong, dùng `python scripts/check.py --log build/uart.log` để đối chiếu từng digest. Mỗi lần thu cần một tên tệp mới.

## 4. Thanh ghi và cách gửi nhiều block

MicroBlaze ánh xạ `sha_lite_ip_0` tại `0x44A00000` và `axi_uartlite_0` tại `0x40600000`. Mỗi vùng có kích thước 64 KiB. Các offset dưới đây tính bằng byte và căn theo từ 32 bit.

| Offset | Thanh ghi | Truy cập | Chức năng |
|---|---|---|---|
| `0x00` | CTRL | Ghi | Bit 0 START, bit 1 NEXT, bit 2 MORE |
| `0x04` | STATUS | Đọc | Bit 0 BUSY, bit 1 DONE, bit 2 NEXT_READY |
| `0x10–0x4C` | BLOCK[0..15] | Đọc/ghi | 16 từ của block hiện tại. Byte đầu ở bit 31..24 của BLOCK[0] |
| `0x50–0x6C` | HASH[0..7] | Đọc | 8 từ của digest, HASH[0] chứa 32 bit cao nhất |

| Block sau khi đệm | Ghi CTRL | STATUS cần chờ |
|---|---|---|
| Duy nhất | `0x01` | `0x02` DONE |
| Đầu, còn dữ liệu | `0x05` | `0x05` BUSY và NEXT_READY |
| Giữa | `0x06` | `0x05` BUSY và NEXT_READY |
| Cuối của thông điệp nhiều block | `0x02` | `0x02` DONE |

Ví dụ, chuỗi 128 ký tự `a` cần hai block dữ liệu và một block đệm. Firmware nạp 16 từ, đọc lại để kiểm tra rồi gửi lần lượt `0x05 → 0x06 → 0x02`. Sau mỗi lệnh, firmware phải chờ đúng STATUS trước khi ghi block tiếp theo hoặc đọc HASH. Phản hồi ghi AXI chỉ xác nhận giao dịch ghi. DONE được giữ đến lần START tiếp theo.

Bản 1.3 không định nghĩa thanh ghi IP_TAG tại `0x08`. Giá trị đọc mặc định là 0. Testbench VIP để `REQUIRE_IP_TAG=0`. Các tệp driver mẫu của IP Packager được giữ để bảo toàn gói IP. Hãy dùng [firmware của SoC](sw/main.c) cho bản đồ thanh ghi này.

## 5. Dựng lại thiết kế

### Vivado 2025.2

Cài hỗ trợ Artix-7 và board files Digilent `digilentinc.com:arty-a7-35:part0:1.0` cho `xc7a35ticsg324-1L`. Nên dùng đường dẫn ngắn trên Windows. Chạy từng lệnh cần dùng từ thư mục gốc.

```sh
vivado -mode batch -source vivado/build_sha.tcl
vivado -mode batch -source vivado/sim.tcl -tclargs core
vivado -mode batch -source vivado/sim.tcl -tclargs axi
vivado -mode batch -source vivado/sim.tcl -tclargs vip
```

Script tạo project riêng trong `build/hw`, `build/sim_core`, `build/sim_axi` và `build/sim_vip`. Nếu chạy lại, đổi tên thư mục đích cũ trước. Flow phần cứng dùng ràng buộc từ board files nên không nạp chồng tệp XDC tham chiếu. Bitstream và XSA mới nằm trong `build/hw/`.

Để thao tác trong GUI, đặt IP Repository tới `rtl/sha_lite_ip_1_0`, mở project được tạo trong `build/hw` và kiểm tra `sha_soc` bằng **Validate Design**. Tên thư mục IP và tên module có hậu tố `1_0` từ lần đóng gói đầu tiên. Phiên bản thực trong `component.xml` và cả hai BD là `xilinx.com:user:sha_lite_ip:1.3`.

### Vitis 2025.2

1. Tạo Platform Component từ `release/sha_soc_wrapper.xsa` hoặc XSA mới. Chọn `microblaze_0`, hệ điều hành **standalone**, rồi Build Platform.
2. Tạo Application Component và chọn **một** tệp làm chương trình chính. Dùng `sw/main.c` để kiểm thử hoặc `sw/sha_bench.c` để đo tốc độ. Cả hai đều định nghĩa `main()`.
3. Build ứng dụng, chọn đúng bitstream của `sha_soc_wrapper`, mở terminal và nhấn **Run**. Nếu vừa thay XSA, cập nhật platform và kiểm tra lại tệp bitstream trong Run Configuration.

Có thể dùng `mb-gcc` với domain đã export thay cho bước build ứng dụng trong GUI. Thay đường dẫn BSP ví dụ bằng thư mục chứa `Xilinx.spec`, `include/` và `lib/`.

```sh
python vitis/build_app.py platform_sha_lite_ip/export/platform_sha_lite_ip/sw/standalone_microblaze_0
python vitis/build_app.py platform_sha_lite_ip/export/platform_sha_lite_ip/sw/standalone_microblaze_0 --bench
xsdb vitis/run_sha.tcl release/sha_soc_wrapper.bit build/sw/sha_bench.elf
```

Benchmark dùng nhịp phát UART Lite để ước lượng số chu kỳ. Tại 100 MHz, chia số chu kỳ cho 100 để được µs. Kiểm tra dòng `32 lenh nop` xấp xỉ 32 chu kỳ và số phép đo cạn hàng đợi bằng 0 trước khi dùng kết quả.

## 6. Kiểm chứng và hiệu năng

| Phạm vi | Kết quả | Nguồn |
|---|---|---|
| Lõi SHA-256 | ShortMsg 65/65, LongMsg 64/64 và 100/100 điểm kiểm tra Monte Carlo | Báo cáo, Bảng 13 |
| Wrapper AXI4-Lite | 7 lượt băm, gồm thông điệp rỗng và khởi động lại sau nhiều block. Có kiểm tra WSTRB | [Log XSim wrapper](results/axi_xsim.log) |
| AXI VIP | Đọc ghi 16 từ BLOCK, kiểm tra STATUS/HASH chỉ đọc và băm 3, 56, 128 byte | [Log XSim VIP](results/vip_xsim.log) |
| Kit Arty A7-35T | 24 vector nhiều block, tổng 158 block, và 3 ca một block chạy bổ sung | Báo cáo, Hình 38–39 |
| Firmware gộp `main.c` | 27/27 ca, 161 block trên mô hình phần mềm | [Log mô hình](results/firmware_model.txt) |

Bộ 27 ca gồm thông điệp rỗng, `abc`, các mốc đệm 55/56 và 119/120 byte, biên 64/128 byte, dữ liệu nhị phân và thông điệp đến 4.096 byte. Tập này dùng để kiểm tra chức năng. Bộ NIST mở rộng trong báo cáo được chạy riêng.

Log VIP kèm theo có ba cảnh báo `AWREADY`, `WREADY` và `ARREADY` ở cạnh clock đầu tiên sau khi nhả reset. Bài kiểm tra chức năng kết thúc với `AXI VIP REGISTER TEST PASS`. Các cảnh báo được giữ trong log để tiện đối chiếu.

### Tài nguyên toàn hệ thống

| Chỉ số | Kết quả |
|---|---|
| [Tài nguyên sau placement](reports/sha_soc_wrapper_utilization_placed.rpt) | 3.601 LUT (17,31%), 4.027 FF (9,68%), 16 BRAM tile, 0 DSP |
| [Timing sau routing](reports/sha_soc_wrapper_timing_summary_routed.rpt) | 100 MHz, WNS +1,831 ns, TNS 0 ns, WHS +0,036 ns |
| [Công suất ước tính](reports/sha_soc_wrapper_power_routed.rpt) | 0,212 W, độ tin cậy Medium |
| [DRC](reports/sha_soc_wrapper_drc_routed.rpt) và [Methodology](reports/sha_soc_wrapper_methodology_drc_routed.rpt) | 2 cảnh báo DRC và 5 cảnh báo Methodology |

### Thời gian đo trên kit

Bảng trích từ [Bảng 30 của báo cáo](reports/BaoCao_sha256_ip.pdf). [Tệp CSV](results/benchmark.csv) có cả hệ số tăng tốc so với C trực tiếp.

| Byte | Block | C trực tiếp (µs) | C tối ưu (µs) | IP (µs) | Tăng tốc so với C tối ưu |
|---:|---:|---:|---:|---:|---:|
| 55 | 1 | 207,88 | 79,96 | 8,74 | 9,1× |
| 119 | 2 | 411,43 | 155,60 | 12,88 | 12,1× |
| 247 | 4 | 818,50 | 306,89 | 21,19 | 14,5× |
| 512 | 9 | 1.835,15 | 684,06 | 40,92 | 16,7× |
| 1.024 | 17 | 3.463,59 | 1.289,18 | 74,13 | 17,4× |
| 2.048 | 33 | 6.720,19 | 2.499,44 | 140,55 | 17,8× |
| 4.096 | 65 | 13.233,34 | 4.920,01 | 273,39 | 18,0× |

[Số chu kỳ gốc](results/benchmark_cycles.csv) · [Hướng dẫn khi BLOCK đọc lại sai](results/README.md#khi-đọc-lại-block-bị-sai)

![Vitis trên Arty A7-35T, ba ca một block PASS và bảy phép đo tốc độ](results/arty_benchmark.webp)

## 7. Tác giả

**Trần Huy Trà** · DT070148 · L01  
Khoa Điện tử – Vi mạch, Học viện Kỹ thuật Mật mã  
Môn Thiết kế hệ thống nhúng · Giảng viên hướng dẫn ThS. Nguyễn Thanh Ngọc
