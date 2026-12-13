package ro.pspstream.app;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** Builds messages for the Linux /dev/uhid device (see linux/uhid.h). */
final class Uhid {

    static final int UHID_DESTROY = 1;
    static final int UHID_CREATE2 = 11;
    static final int UHID_INPUT2 = 12;

    static final int BUS_USB = 0x03;
    static final int VENDOR = 0x1209;   // pid.codes open-source vendor id
    static final int PRODUCT = 0x5053;

    /** 16 buttons, hat switch, X/Y stick: matches PadMapper's 5-byte report. */
    static final byte[] GAMEPAD_DESCRIPTOR = {
            0x05, 0x01,                    // Usage Page (Generic Desktop)
            0x09, 0x05,                    // Usage (Game Pad)
            (byte) 0xA1, 0x01,             // Collection (Application)
            0x05, 0x09,                    //   Usage Page (Button)
            0x19, 0x01,                    //   Usage Minimum (1)
            0x29, 0x10,                    //   Usage Maximum (16)
            0x15, 0x00,                    //   Logical Minimum (0)
            0x25, 0x01,                    //   Logical Maximum (1)
            0x75, 0x01,                    //   Report Size (1)
            (byte) 0x95, 0x10,             //   Report Count (16)
            (byte) 0x81, 0x02,             //   Input (Data, Var, Abs)
            0x05, 0x01,                    //   Usage Page (Generic Desktop)
            0x09, 0x39,                    //   Usage (Hat switch)
            0x15, 0x00,                    //   Logical Minimum (0)
            0x25, 0x07,                    //   Logical Maximum (7)
            0x35, 0x00,                    //   Physical Minimum (0)
            0x46, 0x3B, 0x01,              //   Physical Maximum (315)
            0x65, 0x14,                    //   Unit (degrees)
            0x75, 0x04,                    //   Report Size (4)
            (byte) 0x95, 0x01,             //   Report Count (1)
            (byte) 0x81, 0x42,             //   Input (Data, Var, Abs, Null state)
            0x65, 0x00,                    //   Unit (none)
            0x75, 0x04,                    //   Report Size (4)
            (byte) 0x95, 0x01,             //   Report Count (1)
            (byte) 0x81, 0x03,             //   Input (Constant) - padding
            0x09, 0x30,                    //   Usage (X)
            0x09, 0x31,                    //   Usage (Y)
            0x15, 0x00,                    //   Logical Minimum (0)
            0x26, (byte) 0xFF, 0x00,       //   Logical Maximum (255)
            0x75, 0x08,                    //   Report Size (8)
            (byte) 0x95, 0x02,             //   Report Count (2)
            (byte) 0x81, 0x02,             //   Input (Data, Var, Abs)
            (byte) 0xC0                    // End Collection
    };

    private static final int NAME = 128, PHYS = 64, UNIQ = 64, MAX_DESC = 4096;

    static byte[] create2(String name, byte[] descriptor) {
        ByteBuffer b = ByteBuffer.allocate(4 + NAME + PHYS + UNIQ + 2 + 2 + 4 * 4 + MAX_DESC)
                .order(ByteOrder.LITTLE_ENDIAN);
        b.putInt(UHID_CREATE2);
        byte[] n = name.getBytes(StandardCharsets.UTF_8);
        b.put(n, 0, Math.min(n.length, NAME - 1));
        b.position(4 + NAME + PHYS + UNIQ);
        b.putShort((short) descriptor.length);
        b.putShort((short) BUS_USB);
        b.putInt(VENDOR);
        b.putInt(PRODUCT);
        b.putInt(1);   // version
        b.putInt(0);   // country
        b.put(descriptor);
        return b.array();
    }

    static byte[] input2(byte[] report) {
        ByteBuffer b = ByteBuffer.allocate(4 + 2 + report.length).order(ByteOrder.LITTLE_ENDIAN);
        b.putInt(UHID_INPUT2);
        b.putShort((short) report.length);
        b.put(report);
        return b.array();
    }

    static byte[] destroy() {
        return ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(UHID_DESTROY).array();
    }

    private Uhid() {}
}
