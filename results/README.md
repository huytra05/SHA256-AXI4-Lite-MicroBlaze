# Nguồn kết quả

## Đo trên Arty A7-35T

[Ảnh chụp Vitis lúc 14:05](arty_benchmark.webp) ghi lại lần chạy chương trình benchmark trên bo mạch ngày 27/12/2026. Ba thông điệp một block đều PASS. Ba cách băm cho cùng digest ở hai đầu vào được kiểm tra. Phép chuẩn 32 lệnh NOP cho 32,00 chu kỳ và số lần cạn hàng đợi bằng 0.

- [benchmark_cycles.csv](benchmark_cycles.csv) chép số chu kỳ và hệ số tăng tốc từ terminal trong ảnh.
- [benchmark.csv](benchmark.csv) chép thời gian theo micro giây và hệ số làm tròn từ Bảng 30 của [báo cáo](../reports/BaoCao_sha256_ip.pdf). Ở 100 MHz, chia số chu kỳ cho 100 để đổi sang micro giây.

![Kết quả benchmark qua UART trên Arty A7-35T](arty_benchmark.webp)

## Khi đọc lại BLOCK bị sai

[Ảnh lần chạy trước lúc 13:59](arty_readback_fail.webp) cho thấy chỉ 14/16, 13/16 và 1/16 từ đọc lại đúng. STATUS vẫn bằng 0. Lần này không có số đo hiệu năng hợp lệ. Ảnh chưa đủ để kết luận nguyên nhân.

1. Nạp lại đúng cặp bitstream và ELF trong thư mục release. Nếu dùng Vitis, kiểm tra đường dẫn bitstream trong Run Configuration.
2. Đối chiếu Address Editor của sha_soc với firmware. SHA ở 0x44A00000, UART ở 0x40600000.
3. Chạy ứng dụng kiểm thử trước. Khi gặp mã 7, kiểm tra từ BLOCK sai đầu tiên, clock và reset của IP. Chỉ đo tốc độ khi kiểm tra đọc lại đạt 16/16.

## Mô phỏng và kiểm tra phần mềm

- [axi_xsim.log](axi_xsim.log) lấy từ mô phỏng trực tiếp wrapper trong project chỉnh sửa IP.
- [vip_xsim.log](vip_xsim.log) lấy từ lượt AXI VIP cuối trong project Vivado. Ba cảnh báo READY lúc nhả reset được giữ lại. Đường dẫn tuyệt đối ở dòng kết thúc hai log đã được rút gọn.
- [firmware_model.txt](firmware_model.txt) ghi lại quá trình chạy main.c trên máy tính với mô hình thanh ghi AXI và mô hình nén SHA-256 bằng phần mềm. Có thể đối chiếu log với 27 vector bằng lệnh dưới đây, chạy từ thư mục gốc repo.

~~~sh
python scripts/check.py --log results/firmware_model.txt
~~~
