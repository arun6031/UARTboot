
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "hardware/flash.h"
#include "hardware/dma.h"
#include "hardware/watchdog.h"
#include "hardware/structs/scb.h"
#include <stdio.h>
#include <string.h>
#include "bootdef.h"


void getLine(char* buffer) {
    dma_channel_set_write_addr(dma_clear_line_chan, buffer, true);
    dma_channel_wait_for_finish_blocking(dma_clear_line_chan);
    char_count = 0;
    char ch;
    do { ch = uart_getc(UART_ID); } while (ch != ':');
    while (true) {
        ch = uart_getc(UART_ID);
        if (ch == '\n' || ch == '\r') break;
        *buffer++ = ch;
        char_count++;
    }
    *buffer = '\0';
}

unsigned char char_to_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 0;
}

void transformLine(char* buffer) {
    for (int i = 0; i < (char_count / 2); i++) {
        unsigned char top = char_to_nibble(buffer[i * 2]);
        unsigned char bottom = char_to_nibble(buffer[i * 2 + 1]);
        buffer[i] = (top << 4) | bottom;
    }
}

int checkLine(char* source, char* dest) {
    dma_sniffer_set_data_accumulator(0);
    dma_channel_set_read_addr(dma_checksum_chan, source, false);
    dma_channel_set_write_addr(dma_checksum_chan, dest, true);
    dma_channel_wait_for_finish_blocking(dma_checksum_chan);
    return ((~(dma_hw->sniff_data) + 1) & 0xFF);
}

void parseLine(char* buffer) {
    num_bytes = buffer[0];
    address = (buffer[1] << 8) | buffer[2];
    hextype = buffer[3];
    for (int i = 0; i < num_bytes; i++) {
        data_buffer[i] = buffer[i + 4];
    }
    checksum = buffer[num_bytes + 4];
}

int acquireLine(char* source, char* dest) {
    uart_putc(UART_ID, 'A');
    getLine(source);
    transformLine(source);
    if (!checkLine(source, dest)) {
        uart_putc(UART_ID, 'B');
        parseLine(dest);
        return 1;
    }
    return 0;
}


static inline void handleBranch() {
    uint32_t *app_vector_table = (uint32_t *)(XIP_BASE_C + PROGRAM_OFFSET);
    uint32_t app_stack_pointer = app_vector_table[0];
    void (*app_entry_point)(void) = (void (*)(void))app_vector_table[1];
    scb_hw->vtor = (uint32_t)app_vector_table;
    asm volatile("msr msp, %0" : : "r"(app_stack_pointer));
    app_entry_point();
    while (true);
}

static inline void cleanUp() {
    uart_deinit(UART_ID);
    gpio_deinit(BOOTLOAD_PIN);
}

static inline void handleFileStart() {
    programming_address = PROGRAM_OFFSET;
    erasure_address = PROGRAM_OFFSET;
    flashdex = 0;
    first_page_flag = 1;
    dma_channel_set_write_addr(dma_clear_flash_chan, flashbuffer, true);
    dma_channel_wait_for_finish_blocking(dma_clear_flash_chan);
    flash_range_erase(erasure_address, FLASH_SECTOR_SIZE);
    erasure_address += FLASH_SECTOR_SIZE;
}

static inline void handleData() {
    for (int i = 0; i < num_bytes; i++) {
        flashbuffer[flashdex++] = data_buffer[i];
        if (flashdex == 0) { // Wraps from 255 to 0
            if (first_page_flag == 1) {
                dma_channel_set_read_addr(dma_copy_page_chan, flashbuffer, false);
                dma_channel_set_write_addr(dma_copy_page_chan, first_page_buffer, true);
                dma_channel_wait_for_finish_blocking(dma_copy_page_chan);
                first_page_flag = 0;
            } else {
                if (programming_address >= erasure_address) {
                    flash_range_erase(erasure_address, FLASH_SECTOR_SIZE);
                    erasure_address += FLASH_SECTOR_SIZE;
                }
                flash_range_program(programming_address, flashbuffer, FLASH_PAGE_SIZE);
            }
            programming_address += FLASH_PAGE_SIZE;
            dma_channel_set_write_addr(dma_clear_flash_chan, flashbuffer, true);
            dma_channel_wait_for_finish_blocking(dma_clear_flash_chan);
        }
    }
  
}

static inline void writeLastBuffer() {
    if (flashdex > 0) {
        while (flashdex < FLASH_PAGE_SIZE_C) {
            flashbuffer[flashdex++] = 0xFF; // Pad with erased state
        }
        if (programming_address >= erasure_address) {
            flash_range_erase(erasure_address, FLASH_SECTOR_SIZE_C);
        }
        flash_range_program(programming_address, flashbuffer, FLASH_PAGE_SIZE_C);
    }
}


static inline void writeFirstPage() {
    flash_range_program(PROGRAM_OFFSET, first_page_buffer, FLASH_PAGE_SIZE_C);
}




int main() {
  
    sleep_ms(1000);
    gpio_init(BOOTLOAD_PIN);
    gpio_pull_up(BOOTLOAD_PIN);

    // Check to see if a valid app exists
    if ((flash_target_contents[0] == 0xf2) && (flash_target_contents[1] == 0xeb) &&
        (flash_target_contents[2] == 0x88) && (flash_target_contents[3] == 0x71)) {
        
        if (gpio_get(BOOTLOAD_PIN)) {
            cleanUp();
            handleBranch();
        }
       
    }


    uart_init(UART_ID, BAUD_RATE);
    gpio_set_function(UART_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(UART_RX_PIN, GPIO_FUNC_UART);

    dma_checksum_chan = dma_claim_unused_channel(true);
    dma_clear_line_chan = dma_claim_unused_channel(true);
    dma_clear_flash_chan = dma_claim_unused_channel(true);
    dma_copy_page_chan = dma_claim_unused_channel(true);

        // Config for Checksum DMA (chan 1)
    dma_channel_config c1 = dma_channel_get_default_config(dma_checksum_chan);
    channel_config_set_transfer_data_size(&c1, DMA_SIZE_8);
    channel_config_set_read_increment(&c1, true);
    channel_config_set_write_increment(&c1, true);
    dma_channel_configure(dma_checksum_chan, &c1, dest_buffer, line_buffer, BUFFER_LEN, false);
    dma_sniffer_enable(dma_checksum_chan, 0x0f, true);
    dma_hw->sniff_data = 0;

    // Config for Clear Line Buffer DMA (chan 2)
    dma_channel_config c2 = dma_channel_get_default_config(dma_clear_line_chan);
    channel_config_set_transfer_data_size(&c2, DMA_SIZE_8);
    channel_config_set_read_increment(&c2, false);
    channel_config_set_write_increment(&c2, true);
    dma_channel_configure(dma_clear_line_chan, &c2, line_buffer, &zeroval, BUFFER_LEN, false);

    // Config for Clear Flash Buffer DMA (chan 3)
    dma_channel_config c3 = dma_channel_get_default_config(dma_clear_flash_chan);
    channel_config_set_transfer_data_size(&c3, DMA_SIZE_8);
    channel_config_set_read_increment(&c3, false);
    channel_config_set_write_increment(&c3, true);
    dma_channel_configure(dma_clear_flash_chan, &c3, flashbuffer, &zeroval, FLASH_PAGE_SIZE_C, false);

    // Config for Copy Page DMA (chan 4)
    dma_channel_config c4 = dma_channel_get_default_config(dma_copy_page_chan);
    channel_config_set_transfer_data_size(&c4, DMA_SIZE_8);
    channel_config_set_read_increment(&c4, true);
    channel_config_set_write_increment(&c4, true);
    dma_channel_configure(dma_copy_page_chan, &c4, first_page_buffer, flashbuffer, FLASH_PAGE_SIZE_C, false);
    
    char line_buffer[60];
    uart_puts(UART_ID, "\n UARTBoot");
//Boot State Machine
    while (true) {
        

        if (acquireLine(line_buffer, dest_buffer)) {
            switch (hextype) {
                case 0x00: handleData(); break;
                case 0x04: handleFileStart(); break;
                case 0x01:
                    writeLastBuffer();
                    writeFirstPage();
                    uart_puts(UART_ID, "\nProgramming complete. Branching\n");
                     uart_puts(UART_ID, "Halting.\n");
                    sleep_ms(100); // Allow UART to send message
                    cleanUp();
                    handleBranch();
                    break;
                default: break;
            }
        } else {
            uart_puts(UART_ID, "CHECKSUM FAILED! Halting.\n");
            while(true);
        }
    }
    return 0;
}