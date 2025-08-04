#define UART_ID         uart0
#define BAUD_RATE       115200
#define UART_TX_PIN     0
#define UART_RX_PIN     1
#define BOOTLOAD_PIN    14 // Hold this pin LOW on boot to force bootloader mode

// --- Flash Memory Layout & Constants ---
#define PROGRAM_OFFSET    12288
#define FLASH_SECTOR_SIZE_C 4096
#define FLASH_PAGE_SIZE_C   256
#define XIP_BASE_C          0x10000000
#define BUFFER_LEN        44


// --- Global Variables ---
// Parser state
int char_count;
unsigned char num_bytes;
unsigned short address;
unsigned char hextype;
char data_buffer[16];
unsigned char checksum;

// Flash programming state
uint32_t programming_address;
uint32_t erasure_address;
unsigned char flashbuffer[FLASH_PAGE_SIZE_C];
uint8_t flashdex = 0;

// "Write first page last" safety feature state
unsigned char first_page_buffer[FLASH_PAGE_SIZE_C];
unsigned char first_page_flag = 0;

int dma_checksum_chan, dma_clear_line_chan, dma_clear_flash_chan, dma_copy_page_chan;
char zeroval = 0x00;
char line_buffer[BUFFER_LEN];
char dest_buffer[BUFFER_LEN];

// Pointer to the application's binary info header to check for a valid app
// The offset 0xD4 was found by inspecting a compiled UF2 file's headers.
uint8_t *flash_target_contents = (uint8_t *)(XIP_BASE_C + PROGRAM_OFFSET + 0xD4);