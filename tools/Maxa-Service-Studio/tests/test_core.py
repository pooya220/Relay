import pathlib, struct, tempfile, unittest, zlib, sys
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from core import (APP_START,FLASH_START,inspect_firmware,parse_mxa,connect_args,read_command,flash_command)

class CoreTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.binary=pathlib.Path(self.tmp.name)/'app.bin'
        self.data=struct.pack('<II',0x20002000,APP_START+0x101)+bytes(512)
        self.binary.write_bytes(self.data)
    def test_valid(self):self.assertTrue(inspect_firmware(str(self.binary)).suitable)
    def test_wrong_origin(self):self.assertFalse(inspect_firmware(str(self.binary),FLASH_START).suitable)
    def test_bad_stack(self):
        self.binary.write_bytes(struct.pack('<II',0x1234,APP_START+0x101)+bytes(512));self.assertFalse(inspect_firmware(str(self.binary)).suitable)
    def test_read_command(self):
        cmd=read_command('STM32_Programmer_CLI.exe','ST-LINK / SWD','COM3',115200,'flash.bin',FLASH_START,0x20000)
        self.assertIn('--upload',cmd);self.assertEqual(cmd[-1],'flash.bin')
    def test_read_outside(self):
        with self.assertRaises(ValueError):read_command('exe','ST-LINK / SWD','COM3',115200,'flash.bin',FLASH_START,0x30000)
    def test_flash_valid(self):
        cmd=flash_command('exe','ST-LINK / SWD','COM3',115200,str(self.binary),APP_START)
        self.assertEqual(cmd[-1],'-v')
    def test_uart(self):
        self.assertEqual(connect_args('UART (ROM bootloader)','COM6',115200),['-c','port=COM6','br=115200'])
    def test_uart_bad_port(self):
        with self.assertRaises(ValueError):connect_args('UART (ROM bootloader)','/dev/tty0',115200)
    def test_mxa(self):
        hdr=struct.pack('<7I',0x31474D49,1,0x4D584101,APP_START,len(self.data),2,zlib.crc32(self.data)&0xFFFFFFFF)
        p=pathlib.Path(self.tmp.name)/'app.mxa';p.write_bytes(hdr+struct.pack('<I',zlib.crc32(hdr)&0xFFFFFFFF)+self.data)
        self.assertEqual(parse_mxa(str(p))['version'],2)
        p.write_bytes(p.read_bytes()[:-1]+b'X')
        with self.assertRaises(ValueError):parse_mxa(str(p))

if __name__=='__main__':unittest.main()