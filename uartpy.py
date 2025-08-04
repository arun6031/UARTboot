import serial
import time
import argparse
import sys

def upload_hex_file(port, baudrate, filename):
    """
    Connects to the specified serial port and uploads a .hex file using
    the 'A'/'B' handshake protocol.
    """
    try:
        # Open the serial port
        ser = serial.Serial(port, baudrate, timeout=3)
        print(f"Opened serial port {port} at {baudrate} baud.")
    except serial.SerialException as e:
        print(f"Error: Could not open port {port}. {e}")
        sys.exit(1)

    try:
        # Open and read the hex file
        with open(filename, 'r') as f:
            hex_lines = f.readlines()
        print(f"Loaded {len(hex_lines)} lines from {filename}.")
    except FileNotFoundError:
        print(f"Error: File not found at {filename}")
        sys.exit(1)

    print("\nStarting upload... (Waiting for initial 'A' from bootloader)")

    # Loop through each line of the hex file
    for i, line in enumerate(hex_lines):
        line = line.strip()
        if not line:
            continue

        # 1. Wait for the 'A' (Advance/Ready) signal from the Pico
        try:
            ser.read_until(b'A')
        except serial.SerialTimeoutException:
            print("\nError: Timed out waiting for 'A' from bootloader. Is it running?")
            ser.close()
            sys.exit(1)

        # 2. Send the next line, encoded as bytes and with a newline
        ser.write(line.encode('ascii') + b'\n')

        # 3. Wait for the 'B' (Buffer OK / Acknowledged) signal
        try:
            ser.read_until(b'B')
        except serial.SerialTimeoutException:
            print(f"\nError: Timed out waiting for 'B' after sending line {i+1}.")
            ser.close()
            sys.exit(1)
        
        # Print progress
        print(f"  - Sent line {i + 1}/{len(hex_lines)}: {line[:30]}...")

    print("\nUpload complete!")
    print("Waiting for final 'Branching' message from bootloader...")
    
    # The bootloader should send one final message after the EOF record
    final_message = ser.read_until(b'Halting.\n', timeout=5).decode('ascii', errors='ignore')
    print(f"Pico says: {final_message}")

    # Clean up
    ser.close()
    print("Serial port closed.")


if __name__ == "__main__":
    # Set up command-line argument parsing
    parser = argparse.ArgumentParser(description="Upload a .hex file to the RP2040 serial bootloader.")
    parser.add_argument("port", help="Serial port of the Raspberry Pi Pico (e.g., COM3 or /dev/ttyACM0).")
    parser.add_argument("filename", help="Path to the .hex file to upload.")
    args = parser.parse_args()

    # Call the main function with the provided arguments
    upload_hex_file(args.port, 115200, args.filename)