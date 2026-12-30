/*
 * sha_soc | MicroBlaze standalone | AXI UART Lite | multiblock SHA-256
 * Replace the contents of main.c. Build and Run once. 115200 baud, 8N1.
 * No serial input, IP_TAG, debugger or BSP stdout required.
 * The CPU pads the input. The SHA IP processes every block.
 *
 * Byte-oriented CAVP entries are from the earlier SHA256ShortMsg.rsp
 * and SHA256LongMsg.rsp tables, numbered from 1 in that firmware.
 * Each embedded reference digest was cross-checked with Python hashlib.
 * This selected set is a functional check and does not confer certification.
 */
#include <stdint.h>
#include <string.h>
#include "xparameters.h"
#include "xil_io.h"

/* Byte addresses from the MicroBlaze data map in sha_soc. */
#define SHA_BASE  0x44A00000U
#define UART_BASE 0x40600000U
#if defined(XPAR_SHA_LITE_IP_0_BASEADDR)
# define BSP_SHA_BASE XPAR_SHA_LITE_IP_0_BASEADDR
#elif defined(XPAR_SHA_LITE_IP_0_S00_AXI_BASEADDR)
# define BSP_SHA_BASE XPAR_SHA_LITE_IP_0_S00_AXI_BASEADDR
#elif defined(XPAR_XSHA_LITE_IP_0_BASEADDR)
# define BSP_SHA_BASE XPAR_XSHA_LITE_IP_0_BASEADDR
#endif
#if defined(XPAR_AXI_UARTLITE_0_BASEADDR)
# define BSP_UART_BASE XPAR_AXI_UARTLITE_0_BASEADDR
#elif defined(XPAR_XUARTLITE_0_BASEADDR)
# define BSP_UART_BASE XPAR_XUARTLITE_0_BASEADDR
#elif defined(XPAR_UARTLITE_0_BASEADDR)
# define BSP_UART_BASE XPAR_UARTLITE_0_BASEADDR
#endif
#if defined(BSP_SHA_BASE) && (BSP_SHA_BASE != SHA_BASE)
# error "SHA base differs from sha_soc. Check Address Editor and platform XSA."
#endif
#if defined(BSP_UART_BASE) && (BSP_UART_BASE != UART_BASE)
# error "UART base differs from sha_soc. Check Address Editor and platform XSA."
#endif

/* AXI UART Lite: polling with the hardware baud rate, no interrupt handler. */
enum { UL_TX=0x04U, UL_STATUS=0x08U, UL_TX_FULL=8U };

static void tx(char ch)
{
    while ((Xil_In32((UINTPTR)UART_BASE + UL_STATUS) & UL_TX_FULL) != 0U) {}
    Xil_Out32((UINTPTR)UART_BASE + UL_TX, (u32)(u8)ch);
}

static void uart_text(const char *s)
{
    while (*s != '\0') tx(*s++);
}

static void dec(u32 n)
{
    char buf[10];
    unsigned i = 0;
    do {
        buf[i++] = (char)('0' + n % 10U);
        n /= 10U;
    } while (n != 0U);
    while (i != 0U) tx(buf[--i]);
}

static void hex8(u32 n)
{
    static const char digits[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 8; ++i)
        tx(digits[(n >> (28U - 4U*i)) & 15U]);
}

static void field(const char *label, u32 n)
{
    uart_text(label);
    uart_text("0x");
    hex8(n);
}

enum { CTRL=0x00U, STATUS_REG=0x04U, BLOCK0=0x10U, HASH0=0x50U };
enum { CMD_START=1U, CMD_NEXT=2U, CMD_MORE=4U };
enum { ST_IDLE=0U, ST_BUSY=1U, ST_DONE=2U, ST_WAIT_NEXT=5U };
enum { RES_OK=0, RES_BUSY=2, RES_TIMEOUT=3, RES_BAD_HASH=4,
       RES_BAD_EVENT=5, RES_BLOCK_IO=7, RES_BAD_STATE=8 };
#define POLL_LIMIT 100000U
/* Set to 1 to print every command and status, including long tests. */
#ifndef TRACE_ALL_BLOCKS
#define TRACE_ALL_BLOCKS 0
#endif

typedef enum {
    LITERAL, REPEAT_A, COUNT_UP, ALL_ZERO, ALL_FF, ALTERNATE, MIXED
} input_kind;

typedef struct {
    const char *name;
    input_kind kind;
    const u8 *bytes;
    u32 length;
    u32 expected[8];
} test_vector;

static const u8 standard56[] =
    "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

static const u8 standard112[] =
    "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
    "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";

static const u8 cavp_short58[] =
    "\x4C\xAC\xE4\x22\xE4\xA0\x15\xA7\x54\x92\xB3\xB3\xBB\xFB\xDF\x37"
    "\x58\xEA\xFF\x4F\xE5\x04\xB4\x6A\x26\xC9\x0D\xAC\xC1\x19\xFA\x90"
    "\x50\xF6\x03\xD2\xB5\x8B\x39\x8C\xAD\x6D\x6D\x9F\xA9\x22\xA1\x54"
    "\xD9\xE0\xBC\x43\x89\x96\x82\x74\xB0";

static const u8 cavp_short64[] =
    "\xE2\xF7\x6E\x97\x60\x6A\x87\x2E\x31\x74\x39\xF1\xA0\x3F\xCD\x92"
    "\xE6\x32\xE5\xBD\x4E\x7C\xBC\x4E\x97\xF1\xAF\xC1\x9A\x16\xFD\xE9"
    "\x2D\x77\xCB\xE5\x46\x41\x6B\x51\x64\x0C\xDD\xB9\x2A\xF9\x96\x53"
    "\x4D\xFD\x81\xED\xB1\x7C\x44\x24\xCF\x1A\xC4\xD7\x5A\xCE\xEB";

static const u8 cavp_short65[] =
    "\x5A\x86\xB7\x37\xEA\xEA\x8E\xE9\x76\xA0\xA2\x4D\xA6\x3E\x7E\xD7"
    "\xEE\xFA\xD1\x8A\x10\x1C\x12\x11\xE2\xB3\x65\x0C\x51\x87\xC2\xA8"
    "\xA6\x50\x54\x72\x08\x25\x1F\x6D\x42\x37\xE6\x61\xC7\xBF\x4C\x77"
    "\xF3\x35\x39\x03\x94\xC3\x7F\xA1\xA9\xF9\xBE\x83\x6A\xC2\x85\x09";

static const u8 cavp_long1[] =
    "\x45\x11\x01\x25\x0E\xC6\xF2\x66\x52\x24\x9D\x59\xDC\x97\x4B\x73"
    "\x61\xD5\x71\xA8\x10\x1C\xDF\xD3\x6A\xBA\x3B\x58\x54\xD3\xAE\x08"
    "\x6B\x5F\xDD\x45\x97\x72\x1B\x66\xE3\xC0\xDC\x5D\x8C\x60\x6D\x96"
    "\x57\xD0\xE3\x23\x28\x3A\x52\x17\xD1\xF5\x3F\x2F\x28\x4F\x57\xB8"
    "\x5C\x8A\x61\xAC\x89\x24\x71\x1F\x89\x5C\x5E\xD9\x0E\xF1\x77\x45"
    "\xED\x2D\x72\x8A\xBD\x22\xA5\xF7\xA1\x34\x79\xA4\x62\xD7\x1B\x56"
    "\xC1\x9A\x74\xA4\x0B\x65\x5C\x58\xED\xFE\x0A\x18\x8A\xD2\xCF\x46"
    "\xCB\xF3\x05\x24\xF6\x5D\x42\x3C\x83\x7D\xD1\xFF\x2B\xF4\x62\xAC"
    "\x41\x98\x00\x73\x45\xBB\x44\xDB\xB7\xB1\xC8\x61\x29\x8C\xDF\x61"
    "\x98\x2A\x83\x3A\xFC\x72\x8F\xAE\x1E\xDA\x2F\x87\xAA\x2C\x94\x80"
    "\x85\x8B\xEC";

static const u8 cavp_long4[] =
    "\x5F\x66\x4B\xE0\xC0\xF3\xD2\xFC\x9A\x1A\x7E\xD6\xB5\x15\xEF\x9C"
    "\x52\xAD\x1C\x7F\xB3\xAC\xF2\xC2\xDE\x94\x3E\x10\x9F\x91\xCC\x12"
    "\xCC\xAD\xD0\x41\xCC\x43\x86\xF9\x5A\xB6\x16\xCF\x87\x62\xBA\x25"
    "\xFE\xD3\x22\xFC\x8C\x35\x18\x09\xE0\x0C\x60\x0A\x8F\x26\xE2\x5A"
    "\x5B\xCD\x0B\xC3\xB4\x41\x70\x94\x7F\x65\xB4\xF4\x17\xB8\xAC\x76"
    "\x91\x87\xC2\xEE\x45\x61\x97\x82\x89\xCC\xED\x04\xC0\x36\xC3\x7F"
    "\x94\x2E\xC1\x0F\x7F\xD4\xD7\xF6\x90\x8E\x22\xED\x6C\xFD\x0F\xB8"
    "\x93\x30\xC2\xFD\xE4\x17\xB9\x56\x64\x3A\xAC\xA5\x3B\xAA\xB8\xA8"
    "\xFF\x38\xBD\xCD\x35\xE6\x05\x47\x15\x9B\x26\x61\x8E\x1B\x29\x12"
    "\x8A\x35\xEB\xD2\x73\x3F\xC4\xAD\xF6\xBF\x67\x96\x07\x6B\x09\xFD"
    "\x25\x54\xC6\xA4\xDF\x5E\x40\xAE\x97\xF3\x89\xF9\x86\xF8\x43\xAD"
    "\x00\x00\x05\x15\xF9\xC0\x01\xAE\xC9\xC4\xE4\x7E\x2C\x60\xFE\xA7"
    "\x8D\xE8\xA3\x3C\x84\x23\xD1\x53\x9D\xFE\x12\x5C\x5B\x7E\xA4\xB1"
    "\x7C\xF8\xD8\x6E\x7F\x84\xB8\x82\x64\xAF\xEC\x06\xB3\x70\xDF\xCE"
    "\xBF\x5E\x1D\x3E\x2C\x1F\x00\x5F\xAF\x24\x8B\x32\x15\x93\x96\x45"
    "\x87\x85\x2B\x83\x0C\x72\x31\x50\x4F\xE9\x47\xD6\xA3\x85\xF3\x99"
    "\x44\x1C\xFC\x52\xDF\x39\x14\xFA\x55\xCD\xBA\x25\xBD\x21\x5F\x91"
    "\xA8\x0F\xC8\xFF\xA8\x72\xB3\x41\x13\xDB\xBD\x95\x04\x86\x83\x31"
    "\xA3\x8C\x08\x1F\xA6\x59\x57\x4B\x18\x61\x69\xDB\x59\x0F\x48\xBE"
    "\x67\xFE\x75\x88\x5B\x6C\x87\x7D\x37\xEC\x16\xEB\xDE\x5A\xD7\xBE"
    "\x64\x14\x08\x4E\x88\x67\x0F\x7B\x7F\x48\x5E\xFC\xF4\x45\x99\xF4"
    "\x4C\xBB\xFB\xC6\x2E\x48\xF6\x2B\x43\x83\x19\x82\x3A\xEB\x37\x67"
    "\x10\x1E\xC6\x86\x8E\x4C\x85\xB1\x13\xEA\x62\x31\x93\xAB\x9A\x5A"
    "\xE0\xAC\x22\x63\x28\xEE\x46\x74\xBF\x0A\x90\xFF\x1F\x20\xEB\x54"
    "\x2E\x11\x08\x70\xBF\xEE\x01\x16\x5A\xB0\x3C\x22\x40\x29\x93\x19"
    "\xAA\x3A\xB1\x04\x52\x47\xBF\x7F\x34\xE8\x41\x0D\x96\xE1\x3A\xAE"
    "\x46\x55\x97\xB4\x23\x36\xCA\xD2\xDE\x00\xB6\x76\x02\xA7\xCB\x58"
    "\x32\xCD\x72\x53\xB2\x39\xAB\x75\x2A\x85\xF4\x52\xA6\x16\x6E\x9D"
    "\xE0\x52\x3B\xF9\xC2\x0C\x2A\x0C\x27\x43\x96\xD5";

static const u8 cavp_long8[] =
    "\x9C\x4B\xDC\x3B\x1A\xF6\xAB\x9D\xC7\xBD\x2D\xD9\x0E\x2E\x42\x9A"
    "\x07\xD5\xDD\x5C\x48\xBB\x70\x16\xFE\x2C\xA5\x1D\x3C\xBD\x4F\x45"
    "\x92\x8E\xA0\x49\xE2\xCD\x9C\x6D\x6F\x7B\xCD\x61\x37\x73\x39\x69"
    "\x83\xA8\x91\xBB\xBC\xAE\xAB\x28\x80\x7C\x32\xFF\xF5\x70\x9D\x2F"
    "\x5D\x93\x5D\xAB\xEB\x1F\x5B\x13\xD5\x3E\xA1\x90\xAB\x15\x57\x00"
    "\xE7\x01\xF2\x53\xC5\x20\xA8\x34\x55\x14\x27\xEC\xCE\x03\x86\x84"
    "\x25\xE2\x7C\x2A\xDE\xF4\xD0\xD7\x23\x8D\x10\x2E\x13\x1C\x86\xA6"
    "\x5C\x68\x68\xEB\x0C\x1A\x4F\x82\xA4\x7C\xEA\xAC\x6E\x80\xF4\x8E"
    "\x11\x04\x63\x8E\x63\x54\xE3\x00\x7E\xF1\x82\x02\x16\x91\xAD\xA4"
    "\x0A\x66\x5B\x4D\x38\xA3\x88\x5A\x96\x3D\xE5\x07\x7F\xEE\xCE\x93"
    "\x4A\x80\x7C\x9F\x21\x48\x7C\xD8\x10\xF1\x5F\xD5\x5D\x7B\xB4\x42"
    "\x18\x82\x33\x3F\xF2\xC4\x3B\x03\x53\xDE\x7F\xC5\xA6\x56\xFC\xDC"
    "\xF8\xDE\x2E\x25\xC1\xD7\x83\xA5\x01\x15\x10\x6F\x8F\xE2\x82\xC8"
    "\xAE\x45\x58\x8A\xE2\x84\x50\xC6\x02\xE7\x1F\xAD\x8D\xBF\x65\xB1"
    "\x41\xA7\xE0\xE7\xEA\x0A\xE0\xB0\x79\xE5\xFB\x98\x55\xCE\x01\x7E"
    "\xF6\x36\x33\xF6\xAF\xEB\xAF\xEB\xCB\xE0\x2F\x89\xDC\x31\xF3\x59"
    "\x50\x62\xFC\xAE\x45\xE8\x7B\x41\x9F\xEA\x89\x18\x57\x48\x18\xAC"
    "\x15\xDD\x2A\x4A\x02\x01\x41\xBA\xD7\x52\x16\x1F\x3B\xB5\x8D\x1E"
    "\x4B\x97\xE9\x42\x7A\x79\x3C\x9F\x9B\xAB\x22\xB6\x3C\x57\xAF\x99"
    "\x36\xC2\xA6\x50\x82\xCF\xEC\x7A\x4E\xC5\x3C\x37\x50\x51\x1B\x46"
    "\x5B\xCF\x0F\x6B\x30\xC5\x0C\x14\x96\xB0\x2F\x3B\xAD\x04\xAF\x8E"
    "\x7F\x6E\x10\xCE\xD8\x5C\x99\x75\x58\xBF\x09\x9B\xC6\x0F\x86\x1A"
    "\xA7\x90\xD6\xF1\x0F\xD5\xD1\xE6\xB8\x82\x16\x70\x51\x56\xFE\xD3"
    "\x18\x68\xCE\x8D\xAB\xB0\x31\xF1\x1B\xCA\xE5\x12\x43\xF7\xB4\xE2"
    "\x58\x65\xA6\x9B\xC1\xB0\x75\x5E\x28\xA8\x41\x1A\xD1\x55\x85\xB0"
    "\x2A\x38\x4A\x55\xA4\xD4\x9A\x37\xC2\x6D\x38\x63\x6F\x10\x8E\xE6"
    "\x95\xD3\xE7\x32\xEB\x5E\xDE\xC4\x0F\xAA\x16\x04\xD4\x09\x2C\x6D"
    "\xDD\x67\xEA\xED\x6B\xCF\xBE\x8F\x73\x31\x6A\x57\xF4\x62\xFC\x6D"
    "\x87\x64\x01\x7F\x38\xE8\xF6\x60\x94\x11\xFF\xF5\x03\x7B\xDC\x51"
    "\x58\x7C\x18\x1F\xA7\xA9\x83\x40\x56\x9C\xE3\xB6\x77\xF5\xE7\xC1"
    "\x55\x9F\x5C\x47\x4D\x55\xA3\x79\xE0\x64\x63\xB4\x06\xB2\x7B\xA5"
    "\xC4\xFF\x3B\xB1\x00\x6B\xD3\x94\x95\x38\x0B\x48\xA3\xD2\x35\x28"
    "\x28\x0C\x60\x55\xD5\xAD\xCF\x59\x1A\x2B\xAA\x0A\x84\xB6\xF2\xB1"
    "\x48\x78\xBA\x6C\x20\x1C\x95\xD1\x55\x8D\x4B\xD4\x1D\x00\xD0\xEB"
    "\x28\x34\x76\x70\x76\xF8\x61\x46\x6B\xEF\x3B\xBF\x25\x90\x2A\xBD"
    "\x0D\x70\xFF\x18\xAC\xC4\xB1\x40\xC1\x21\x09\x24\x90\x87\x9E\x52"
    "\x7C\x9E\x04\x5F\xD8\x3F\x41\x89\xFB\x36\x80\x9B\x92\x47\x0A\x11"
    "\x3B\x6F\x71\x7D\x4F\x6B\x0E\x29\xFE\x7F\xAE\xFE\xA2\x70\x89\xA4"
    "\x4D\xD2\x74\xEB\xA4\x8A\x57\x6A\xF1\x8B\xE0\x66\x73\xE3\x79\xF5"
    "\xF9\xFB\x78\x62\xAF\x1A\x96\xD4\x37\x2C\xA3\x2B\xFB\xC2\x78\x2B"
    "\xC2\x59\x2C\xDC\x82\xDF\x8B\x30\x75\x73\xC3\xE7\x6F\x6D\x61\xB0"
    "\x6F\x9E\x7C\x91\x74\xD9\x30\x88\x92\xB1\x4F\x73\x44\x85\x52\x2D"
    "\x04\xBA\x96\xFA\x19\x48\xC5\x25\xB1\x78\x91\xE7\x2F\xEC\xA9\x8B"
    "\xC6\xDF\xE5\xD0\x47\xAE\xC4\x8F\x37\x97\x19\x9D\x25\xC1\x01\xF3"
    "\x3A\x7D\x18\x0C\x12\xCC\xED\x8F\xCA\x21\xB3\x2E\x5B\x68\x39\xCE"
    "\x26\x46\x1C\xE8\xD0\xA3\x3B\x2F\x4F\x66\x6B\x73\x45\x7F\x6C\xC5"
    "\x8D\x2B\x1C\xDC\x14\x73\xEB\xB7\xEB\xF6\x8F\x84\x9A\xE9\xF9\xC1"
    "\xB6\x5C\x87\xA1\xB6\xBF\x7B\xB1\x02\xA4\xAC\xBB\x4D\xC7\x7B\xEA"
    "\x25\x4B\x09\x30\xC8\x46\xA7\xE5\x3A\x80\x8E\xB1\x94\x78\xD1\xAB"
    "\x9F\xA8\x8F\xC2\xA1\x0A\x6D\x5D\x77\xDB\x43\x3E\xE4\x9F\x16\xAC"
    "\x29\x65\x47\xD1\xD6\x4C\x09\x61\xDF\x46\x18\x7C\xF2\x1C\xA9\xD6"
    "\x08\xB3\x9C\x15\x3B\x8D\xF9\x7A\xD7\x92\x9A\xC4\xB3\x11\x25\x51"
    "\xC2\x02\x3E\x87\xE5\x8E\xFA\x72\x03\xD1\x96\xAE\x5C\xDE\x69\x88"
    "\x1A\x03\x17\x60\x29\x4F\x08\x52";

static const u8 cavp_short57[] =
    "\x2D\x52\x44\x7D\x12\x44\xD2\xEB\xC2\x86\x50\xE7\xB0\x56\x54\xBA"
    "\xD3\x5B\x3A\x68\xEE\xDC\x7F\x85\x15\x30\x6B\x49\x6D\x75\xF3\xE7"
    "\x33\x85\xDD\x1B\x00\x26\x25\x02\x4B\x81\xA0\x2F\x2F\xD6\xDF\xFB"
    "\x6E\x6D\x56\x1C\xB7\xD0\xBD\x7A";

/* Binary messages may contain zero bytes. Exclude only the final C terminator.
 * Keeping the last short message after the longest one checks START reuse.
 */
static const test_vector tests[] = {
    /* 01 | 128 bytes | 3 blocks */
    { "repeat-a", REPEAT_A, NULL, 128U,
      { 0x6836CF13U, 0xBAC400E9U, 0x105071CDU, 0x6AF47084U,
        0xDFACAD4EU, 0x5E302C94U, 0xBFED24E0U, 0x13AFB73EU } },
    /* 02 | 56 bytes | 2 blocks */
    { "standard-56", LITERAL, standard56, (u32)(sizeof(standard56) - 1U),
      { 0x248D6A61U, 0xD20638B8U, 0xE5C02693U, 0x0C3E6039U,
        0xA33CE459U, 0x64FF2167U, 0xF6ECEDD4U, 0x19DB06C1U } },
    /* 03 | 64 bytes | 2 blocks */
    { "repeat-a", REPEAT_A, NULL, 64U,
      { 0xFFE054FEU, 0x7AE0CB6DU, 0xC65C3AF9U, 0xB61D5209U,
        0xF439851DU, 0xB43D0BA5U, 0x997337DFU, 0x154668EBU } },
    /* 04 | 112 bytes | 2 blocks */
    { "standard-112", LITERAL, standard112, (u32)(sizeof(standard112) - 1U),
      { 0xCF5B16A7U, 0x78AF8380U, 0x036CE59EU, 0x7B049237U,
        0x0B249B11U, 0xE8F07A51U, 0xAFAC4503U, 0x7AFEE9D1U } },
    /* 05 | 57 bytes | 2 blocks */
    { "CAVP-Short-58", LITERAL, cavp_short58, (u32)(sizeof(cavp_short58) - 1U),
      { 0x4D54B2D2U, 0x84A67945U, 0x81224E08U, 0xF675541CU,
        0x8FEAB6EEU, 0xFA3AC1CFU, 0xE5DA4E03U, 0xE62F72E4U } },
    /* 06 | 63 bytes | 2 blocks */
    { "CAVP-Short-64", LITERAL, cavp_short64, (u32)(sizeof(cavp_short64) - 1U),
      { 0x18041BD4U, 0x66508300U, 0x1FBA8C54U, 0x11D2D748U,
        0xE8ABBFDCU, 0xDFD9218CU, 0xB02B68A7U, 0x8E7D4C23U } },
    /* 07 | 64 bytes | 2 blocks */
    { "CAVP-Short-65", LITERAL, cavp_short65, (u32)(sizeof(cavp_short65) - 1U),
      { 0x42E61E17U, 0x4FBB3897U, 0xD6DD6CEFU, 0x3DD2802FU,
        0xE67B3319U, 0x53B06114U, 0xA65C7728U, 0x59DFC1AAU } },
    /* 08 | 65 bytes | 2 blocks */
    { "count", COUNT_UP, NULL, 65U,
      { 0x4BFD2C8BU, 0x6F1EEC7AU, 0x2AFEB48BU, 0x934EE4B2U,
        0x69418202U, 0x7E6D0FC0U, 0x75074F2FU, 0xABB31781U } },
    /* 09 | 119 bytes | 2 blocks */
    { "count", COUNT_UP, NULL, 119U,
      { 0xDA18797EU, 0xD7C3A777U, 0xF0847F42U, 0x9724A2D8U,
        0xCD5138E6U, 0xED2895C3U, 0xFA1A6D39U, 0xD18F7EC6U } },
    /* 10 | 120 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 120U,
      { 0xF52B23DBU, 0x1FBB6DEDU, 0x89EF42A2U, 0x3CE0C892U,
        0x2C45F25CU, 0x50B568A9U, 0x3BF1C075U, 0x420BBB7CU } },
    /* 11 | 121 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 121U,
      { 0x335A4616U, 0x92B30BBAU, 0x1D647CC7U, 0x1604E88EU,
        0x676C90E4U, 0xC22455D0U, 0xB8C83F4BU, 0xD7C8AC9BU } },
    /* 12 | 127 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 127U,
      { 0x92CA0FA6U, 0x651EE2F9U, 0x7B884B72U, 0x46A562FAU,
        0x71250FEDU, 0xEFE5EBF2U, 0x70D31C54U, 0x6BFEA976U } },
    /* 13 | 128 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 128U,
      { 0x471FB943U, 0xAA23C511U, 0xF6F72F8DU, 0x1652D9C8U,
        0x80CFA392U, 0xAD805031U, 0x20547703U, 0xE56A2BE5U } },
    /* 14 | 129 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 129U,
      { 0x5099C6A5U, 0x6203F968U, 0x7F7D33F4U, 0xBFDF576DU,
        0x31DC91F6U, 0xB695ECEAU, 0x38B2770CU, 0x87631135U } },
    /* 15 | 183 bytes | 3 blocks */
    { "count", COUNT_UP, NULL, 183U,
      { 0xB1459345U, 0x163AED1CU, 0x356302A5U, 0x230F8912U,
        0x564B04F3U, 0x40610B18U, 0xEF1AA2C4U, 0x7B418981U } },
    /* 16 | 184 bytes | 4 blocks */
    { "count", COUNT_UP, NULL, 184U,
      { 0x82F63A1DU, 0x007FD979U, 0x6756ABBBU, 0xF51C2468U,
        0x84DDE3D7U, 0x9CF9CACAU, 0xCC901462U, 0xAE75E3FFU } },
    /* 17 | 192 bytes | 4 blocks */
    { "FF", ALL_FF, NULL, 192U,
      { 0x8F62C344U, 0xEFF15684U, 0x74FB693BU, 0x8C185266U,
        0x29DB443BU, 0x9653A842U, 0x64189C97U, 0x693605DEU } },
    /* 18 | 193 bytes | 4 blocks */
    { "55-AA", ALTERNATE, NULL, 193U,
      { 0xE5E795A5U, 0x9E20BA62U, 0x757FB0BFU, 0xAF4F6A99U,
        0xBCB35400U, 0x9D511458U, 0xD8F98099U, 0xC142110BU } },
    /* 19 | 163 bytes | 3 blocks */
    { "CAVP-Long-1", LITERAL, cavp_long1, (u32)(sizeof(cavp_long1) - 1U),
      { 0x3C593AA5U, 0x39FDCDAEU, 0x516CDF2FU, 0x15000F66U,
        0x34185C88U, 0xF505B397U, 0x75FB9AB1U, 0x37A10AA2U } },
    /* 20 | 460 bytes | 8 blocks */
    { "CAVP-Long-4", LITERAL, cavp_long4, (u32)(sizeof(cavp_long4) - 1U),
      { 0x044D8235U, 0x32092C22U, 0xA4B48181U, 0xCFB2C796U,
        0xE1F5B98BU, 0xCD713A21U, 0xF70B5AFCU, 0xCEEF1D73U } },
    /* 21 | 856 bytes | 14 blocks */
    { "CAVP-Long-8", LITERAL, cavp_long8, (u32)(sizeof(cavp_long8) - 1U),
      { 0xF574AC85U, 0x532BC0C6U, 0xC4E7614AU, 0x2E084DBCU,
        0x49FBC474U, 0xCDA59314U, 0x4AF28C5CU, 0xC5F293F8U } },
    /* 22 | 1024 bytes | 17 blocks */
    { "zero", ALL_ZERO, NULL, 1024U,
      { 0x5F70BF18U, 0xA0860070U, 0x16E948B0U, 0x4AED3B82U,
        0x103A36BEU, 0xA41755B6U, 0xCDDFAF10U, 0xACE3C6EFU } },
    /* 23 | 4096 bytes | 65 blocks */
    { "mixed", MIXED, NULL, 4096U,
      { 0xB0CD427EU, 0x4E022461U, 0x7B851EC9U, 0x22385B58U,
        0xD359E202U, 0x7C1F9E40U, 0xA22750C4U, 0x07E1B4F1U } },
    /* 24 | 56 bytes | 2 blocks */
    { "CAVP-Short-57", LITERAL, cavp_short57, (u32)(sizeof(cavp_short57) - 1U),
      { 0xCFB88D6FU, 0xAF2DE3A6U, 0x9D36195AU, 0xCEC2E255U,
        0xE2AF2B7DU, 0x933997F3U, 0x48E09F6CU, 0xE5758360U } },
    /* 25..27: single-block messages, 0 to 55 bytes. CTRL must be 0x01 (START, no MORE).
     * 25 |  0 bytes | 1 block | empty message */
    { "empty", LITERAL, NULL, 0U,
      { 0xE3B0C442U, 0x98FC1C14U, 0x9AFBF4C8U, 0x996FB924U,
        0x27AE41E4U, 0x649B934CU, 0xA495991BU, 0x7852B855U } },
    /* 26 |  3 bytes | 1 block | FIPS 180 example "abc" */
    { "abc", LITERAL, (const u8 *)"abc", 3U,
      { 0xBA7816BFU, 0x8F01CFEAU, 0x414140DEU, 0x5DAE2223U,
        0xB00361A3U, 0x96177A9CU, 0xB410FF61U, 0xF20015ADU } },
    /* 27 | 55 bytes | 1 block | longest message that still fits in one block */
    { "count", COUNT_UP, NULL, 55U,
      { 0x463EB28EU, 0x72F82E0AU, 0x96C0A4CCU, 0x53690C57U,
        0x1281131FU, 0x672AA229U, 0xE0D45AE5U, 0x9B598B59U } },
};
#define TEST_COUNT ((u32)(sizeof(tests) / sizeof(tests[0])))

static u32 rd(u32 offset)
{
    return Xil_In32((UINTPTR)SHA_BASE + offset);
}

static void wr(u32 offset, u32 data)
{
    Xil_Out32((UINTPTR)SHA_BASE + offset, data);
}

/* Construct exactly one padded 512-bit block at a time.
 * The length field is a big-endian 64-bit count of original message bits. */
static void make_block(const test_vector *v, u32 index, u32 count, u8 block[64])
{
    const u32 pos = 64U * index;
    u32 n = pos < v->length ? v->length - pos : 0U;
    if (n > 64U) n = 64U;
    memset(block, 0, 64U);
    if (v->kind == LITERAL) {
        if (n != 0U) memcpy(block, v->bytes + pos, n);
    } else {
        for (u32 j = 0; j < n; ++j) {
            const u32 k = pos + j;
            switch (v->kind) {
            case REPEAT_A:  block[j] = 0x61U; break;
            case COUNT_UP:  block[j] = (u8)k; break;
            case ALL_FF:    block[j] = 0xFFU; break;
            case ALTERNATE: block[j] = (k & 1U) ? 0xAAU : 0x55U; break;
            case MIXED:     block[j] = (u8)(37U*k + 11U + (k >> 8)); break;
            case ALL_ZERO:  break;
            case LITERAL:   break;
            }
        }
    }
    /* For an exact multiple of 64, the next block begins with 0x80. */
    if (pos <= v->length && v->length - pos < 64U)
        block[v->length - pos] = 0x80U;
    if (index + 1U == count) {
        const uint64_t bits = (uint64_t)v->length * 8U;
        for (u32 j = 0; j < 8U; ++j)
            block[63U-j] = (u8)(bits >> (8U*j));
    }
}

static u32 pack_be(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static void block_label(u32 number, u32 count)
{
    uart_text("  Block "); dec(number); tx('/'); dec(count);
}

static int wait_status(u32 target, u32 *last)
{
    for (u32 i = 0; i < POLL_LIMIT; ++i) {
        u32 s = rd(STATUS_REG);
        *last = s;
        if (s == target) return RES_OK;
        if (s == ST_DONE || s == ST_WAIT_NEXT) return RES_BAD_EVENT;
        if (s != ST_IDLE && s != ST_BUSY) return RES_BAD_STATE;
    }
    return RES_TIMEOUT;
}

static int submit(const u8 block[64], u32 number, u32 count)
{
    const int final = number == count;
    const u32 cmd = (number == 1U ? CMD_START : CMD_NEXT) | (final ? 0U : CMD_MORE);
    const u32 target = final ? ST_DONE : ST_WAIT_NEXT;
    const int trace = TRACE_ALL_BLOCKS || count <= 4U || number <= 2U ||
                      final || (number % 16U == 0U);
    if (trace) block_label(number, count);

    for (u32 i = 0; i < 16U; ++i)
        wr(BLOCK0 + 4U*i, pack_be(block + 4U*i));

    /* Check every word, including those that contain padding. */
    for (u32 i = 0; i < 16U; ++i) {
        const u32 offset = BLOCK0 + 4U*i;
        const u32 want = pack_be(block + 4U*i);
        const u32 got = rd(offset);
        if (got != want) {
            if (!trace) block_label(number, count);
            uart_text(" BLOCK["); dec(i); field("] at ", SHA_BASE + offset);
            field(" expected=", want); field(" got=", got);
            field(" STATUS=", rd(STATUS_REG));
            uart_text("\r\n  Readback failed. CTRL withheld.\r\n");
            return RES_BLOCK_IO;
        }
    }
    if (trace) {
        uart_text(" readback OK 16/16");
        field(" CTRL=", cmd);
    }
    wr(CTRL, cmd);
    u32 actual = 0U;
    int rc = wait_status(target, &actual);
    if (rc != RES_OK && !trace) {
        block_label(number, count);
        field(" CTRL=", cmd);
    }
    if (trace || rc != RES_OK) {
        field(" STATUS=", actual);
        if (rc != RES_OK) {
            field(" expected=", target);
            uart_text(rc == RES_TIMEOUT ? " TIMEOUT" : " UNEXPECTED");
        }
        uart_text("\r\n");
    }
    return rc;
}

static int check_digest(const test_vector *v)
{
    u32 digest[8];
    for (u32 i = 0; i < 8U; ++i)
        digest[i] = rd(HASH0 + 4U*i);
    uart_text("  SHA256=");
    for (u32 i = 0; i < 8U; ++i) hex8(digest[i]);
    uart_text("\r\n");
    for (u32 i = 0; i < 8U; ++i) {
        if (digest[i] != v->expected[i]) {
            uart_text("  HASH["); dec(i); field("] expected=", v->expected[i]);
            field(" got=", digest[i]); uart_text("\r\n");
            uart_text("  EXPECT=");
            for (u32 j = 0; j < 8U; ++j) hex8(v->expected[j]);
            uart_text("\r\n");
            return RES_BAD_HASH;
        }
    }
    return RES_OK;
}

static int run_case(const test_vector *v, u32 *completed)
{
    u8 block[64];
    const u32 count = (v->length + 9U + 63U) / 64U;
    uart_text(" | "); dec(count); uart_text(" blocks | checking STATUS");
    const u32 s = rd(STATUS_REG);
    field("=", s); uart_text("\r\n");
    /* DONE remains set until the next START. */
    if (s == ST_BUSY || s == ST_WAIT_NEXT) return RES_BUSY;
    if (s != ST_IDLE && s != ST_DONE) return RES_BAD_STATE;
    for (u32 i = 0; i < count; ++i) {
        make_block(v, i, count, block);
        int rc = submit(block, i+1U, count);
        if (rc != RES_OK) return rc;
        ++*completed;
    }
    return check_digest(v);
}

int main(void)
{
    u32 passed = 0, attempted = 0, completed = 0;
    uart_text("\r\nSHA-256 | sha_soc | multiblock | "); dec(TEST_COUNT);
    uart_text(" cases\r\n");
    field("SHA_BASE=", SHA_BASE); field(" UART_BASE=", UART_BASE);
    uart_text("\r\n");
    for (u32 i = 0; i < TEST_COUNT; ++i) {
        const test_vector *v = &tests[i];
        uart_text("\r\n["); dec(i+1U); tx('/'); dec(TEST_COUNT);
        uart_text("] "); uart_text(v->name);
        uart_text(" | "); dec(v->length); uart_text(" bytes");
        ++attempted;
        int rc = run_case(v, &completed);
        if (rc == RES_OK) {
            ++passed;
            uart_text("PASS\r\n");
        } else {
            uart_text("FAIL case="); dec(i+1U);
            uart_text(" code="); dec((u32)rc); uart_text("\r\n");
            /* A digest mismatch followed DONE, so a fresh START is safe.
             * On a bus, state or timeout error avoid any further commands. */
            if (rc != RES_BAD_HASH) {
                uart_text("STOP. Check the last block and STATUS above.\r\n");
                break;
            }
        }
    }
    uart_text("\r\nBlocks completed="); dec(completed);
    uart_text(" | failed="); dec(attempted-passed);
    uart_text(" | skipped="); dec(TEST_COUNT-attempted); uart_text("\r\n");
    uart_text(passed == TEST_COUNT ? "Result: PASS (" : "Result: FAIL (");
    dec(passed); tx('/'); dec(TEST_COUNT); uart_text(" passed)\r\n");
    for (;;) { /* One pass per Vitis Run. */ }
}
