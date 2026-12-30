# Keyboard test: how to install it

You need: the Heltec board, a USB data cable, a computer with Chrome or Edge, and the file `deck-test-1.0.bin`.

## Install
1. Connect the board to the computer.
2. Open https://espressif.github.io/esptool-js/ in Chrome or Edge.
3. Under **Program**, set Baudrate to **460800**. Click **Connect** and choose **CP2102 USB to UART Bridge Controller**.
4. In the table, change **Flash Address** to **0x0**. Click **Choose File** and pick `deck-test-1.0.bin`.
5. Click **Program** and wait until it is finished.
6. Press the **RST** button on the board.

This replaces the program that is on the board now.
If **Connect** fails: hold **PRG**, press and release **RST**, release **PRG**, then try again.

## Test
1. On your phone, disconnect the keyboard in nRF Connect, or turn Bluetooth off. The keyboard can only talk to one device.
2. The screen shows SEARCHING. Turn the keyboard on and start its pairing mode.
3. If the screen shows six numbers, type them on the keyboard and press Enter.
4. When the screen shows CONNECTED, type a few words.
5. Move one finger on the touchpad. Then tap, and press the left and right buttons.
6. Turn the keyboard off and on. It should connect again without pairing.

What the touchpad box means:
- **a moving +**: the touchpad works over Bluetooth LE.
- **not moved**: the keyboard says it has a touchpad, but it has sent nothing yet.
- **not listed**: the keyboard does not say that it has a touchpad.

Board button **PRG**: a short press clears the text. Hold it for 3 seconds to forget the keyboard.

## Save the log
On the same web page, reload it, go to **Console**, choose **115200**, click **Start** and choose the same port.
Press **RST** on the board, do the test again, then copy the text and send it.
The log contains every key you press, so do not type passwords.
