"""No network, board, camera, or credentials needed."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch, MagicMock
import io

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ct


class Tools(unittest.TestCase):
    def test_v14_budget(self):
        import release
        release.check_v14_budget(2_032_128, 93_836)
        with self.assertRaisesRegex(RuntimeError, "Image"):
            release.check_v14_budget(2_032_129, 89_368)
        with self.assertRaisesRegex(RuntimeError, "Static RAM"):
            release.check_v14_budget(1_935_360, 93_837)

    def test_offline_plan_has_no_lab_identifiers(self):
        with patch.object(ct, "application", return_value=b"test"), patch("sys.stdout", new_callable=io.StringIO) as output:
            ct.main("plan")
        plan = output.getvalue()
        self.assertIn("0x10000", plan)
        self.assertIn(ct.digest(b"test"), plan)
        self.assertNotIn(ct.ID, plan)
        self.assertNotIn(ct.HOST, plan)

    def test_tricolor_plan_is_offline(self):
        with patch.object(ct, "application", return_value=b"test") as read, patch("sys.stdout", new_callable=io.StringIO) as output:
            ct.main("plan-4.2c")
        read.assert_called_once_with(ct.BUILD_42C, tricolor=True)
        self.assertNotEqual(ct.BUILD_42C,ct.BUILD)
        self.assertIn("ST7306",output.getvalue())
        self.assertNotIn(ct.ID,output.getvalue())

    def test_checkout_without_private_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            for path in ("tools/arduino-cli.exe","rlcd.ps1","CyberTerm/firmware/CyberTerm/CyberTerm.ino",
                         "libraries/ssh-client/LibSSH_ESP32-5.10.0/client.ready",
                         "libraries/ssh-client/LibSSH_ESP32-5.10.0/src/libssh_esp32.h",
                         "ESP32-S3-RLCD-4.2/.github/product.json",
                         "ESP32-S3-RLCD-4.2/examples/arduino/libraries/U8g2/library.properties",
                         "data/packages/esp32/hardware/esp32/3.3.12/platform.txt"):
                target=(root if path.startswith(("rlcd.","CyberTerm/")) else root/".cyberterm")/path
                target.parent.mkdir(parents=True,exist_ok=True)
                target.touch()
            with patch.object(ct,"ROOT",root),patch.object(ct,"CT",root/"CyberTerm"),patch.object(ct,"LOCAL",root/".cyberterm"),\
                    patch.object(ct,"KNOWN",root/"known_hosts"),patch("sys.stdout",new_callable=io.StringIO):
                ct.doctor()
                with self.assertRaisesRegex(RuntimeError,"host key"):
                    ct.main("status")
                (root/".cyberterm/tools/arduino-cli.exe").unlink()
                with self.assertRaisesRegex(RuntimeError,"Init"):
                    ct.doctor()

    def test_board(self):
        for value in ("missing","/dev/ttyS0","/dev/ttyACM0\n/dev/ttyACM1"):
            with patch.object(ct,"run",return_value=value),self.assertRaises(RuntimeError):
                ct.identify(None)
        with patch.object(ct,"run",return_value="/dev/ttyACM12"):
            self.assertEqual(ct.identify(None),"ttyACM12")

    def test_application(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            part=root/"CyberTerm.ino.partitions.bin"
            part.write_bytes(b"p")
            args=root/"flash_args"
            args.write_text("0x10000 CyberTerm.ino.bin")
            img=root/"CyberTerm.ino.bin"
            data=bytearray(64)
            data[0]=233
            data[12]=9
            img.write_bytes(data)
            with patch.object(ct,"PARTITION",ct.digest(b"p")):
                self.assertEqual(ct.application(root),data)
                with self.assertRaisesRegex(RuntimeError,"controller"):ct.application(root,tricolor=True)
                img.write_bytes(data+b"ST7306")
                with self.assertRaisesRegex(RuntimeError,"controller"):ct.application(root)
                self.assertEqual(ct.application(root,tricolor=True),data+b"ST7306")
                img.write_bytes(data)
                part.write_bytes(b"changed")
                with self.assertRaises(RuntimeError):ct.application(root)
                part.write_bytes(b"p")
                args.write_text("0x0 CyberTerm.ino.merged.bin")
                with self.assertRaises(RuntimeError):ct.application(root)
                args.write_text("0x10000 CyberTerm.ino.bin")
                data[12]=0
                img.write_bytes(data)
                with self.assertRaises(RuntimeError):ct.application(root)

    def test_active_session(self):
        for procs in (["login","bash"],["vi"],["agetty","bash"],["top"]):
            with patch.object(ct,"port_users",return_value=procs), patch.object(ct,"stage") as upload:
                with self.assertRaises(RuntimeError):ct.flash(None,"ttyACM0",b"")
                with self.assertRaises(RuntimeError):ct.install(None,"ttyACM0")
                upload.assert_not_called()

    def test_no_install_without_dsr(self):
        with patch.object(ct,"port_users",return_value=[]),patch.object(ct,"stage") as upload:
            with patch.object(ct,"run",side_effect=RuntimeError("No DSR")):
                with self.assertRaisesRegex(RuntimeError,"No DSR"):ct.install(None,"ttyACM0")
            upload.assert_not_called()

    def test_capture_guard(self):
        for fg in ("login","bash","agetty","", "top\nbash","vim"):
            with patch.object(ct,"run",return_value=fg) as cmd,self.assertRaises(RuntimeError):
                ct.capture(None,"ttyACM0",fg=="vim")
            self.assertEqual(cmd.call_count,1)

    def test_camera_integrity(self):
        from PIL import Image
        stream=io.BytesIO()
        Image.new("RGB",(1920,1080)).save(stream,format="JPEG")
        data=stream.getvalue()
        helper=ct.digest((ct.ROOT/"RDK-X5-RLCD-Terminal/capture.py").read_bytes())
        client=MagicMock()
        s=client.open_sftp.return_value.__enter__.return_value
        s.open.return_value.__enter__.return_value.read.return_value=data
        with tempfile.TemporaryDirectory() as tmp,patch.object(ct,"LOCAL",Path(tmp)):
            with patch.object(ct,"run",side_effect=["top",helper,"bad"]):
                with self.assertRaises(RuntimeError):ct.capture(client,"ttyACM0",True)
            self.assertFalse(list(Path(tmp).rglob("*.jpg")))
            with patch.object(ct,"run",side_effect=["top",helper,ct.digest(data)]):
                ct.capture(client,"ttyACM0",True)
            self.assertEqual(next(Path(tmp).rglob("*.jpg")).read_bytes(),data)

    def test_sftp_mismatch(self):
        with patch.object(ct,"run",side_effect=["/root/cyberterm-stage.abcd1234","wrong"]):
            with self.assertRaises(RuntimeError):ct.stage(MagicMock(),{"CyberTerm.bin":b"data"})

    def test_release_fqbn_modes(self):
        import json, release
        with tempfile.TemporaryDirectory() as tmp:
            bdir = Path(tmp)
            elf = bdir / "CyberTerm.ino.elf"
            elf.write_bytes(b"fake-elf")
            img = bytearray(256)
            img[176:208] = bytes.fromhex(ct.digest(b"fake-elf"))
            opts = bdir / "build.options.json"
            plat = bdir / "data/packages/esp32/hardware/esp32/3.3.12/platform.txt"
            plat.parent.mkdir(parents=True, exist_ok=True)
            plat.write_text("recipe.size.regex=^(?:\\.text)\\s+([0-9]+).*\n"
                            "recipe.size.regex.data=^(?:\\.data)\\s+([0-9]+).*\n", encoding="utf-8")
            fake_size = ".text 1000 0\n.data 200 0\n"
            for mode in ("hwcdc", "default"):
                opts.write_text(json.dumps({"fqbn": f"esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,USBMode={mode},CDCOnBoot=cdc"}), encoding="utf-8")
                with patch.object(ct, "BUILD", bdir), patch.object(ct, "LOCAL", bdir), \
                        patch("subprocess.check_output", return_value=fake_size):
                    self.assertEqual(release.build_metrics(bytes(img)), [1000, 200])
            opts.write_text(json.dumps({"fqbn": "esp32:esp32:esp32c3:USBMode=hwcdc"}), encoding="utf-8")
            with patch.object(ct, "BUILD", bdir), patch.object(ct, "LOCAL", bdir), \
                    self.assertRaisesRegex(RuntimeError, "Unexpected board"):
                release.build_metrics(bytes(img))

    def test_feature_config(self):
        import features
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            ex = d / "Features.h.example"
            loc = d / "Features.h"
            res = d / "FeatureResolved.h"
            ex.write_text("#define CT_FEATURE_PING 1\n#define CT_FEATURE_SCP  0\n", encoding="utf-8")

            # T01: clean init copies example and resolves default +ping -scp
            self.assertTrue(features.ensure_local(ex, loc))
            self.assertEqual(loc.read_bytes(), ex.read_bytes())
            eff, _ = features.resolve(ex, loc, res)
            self.assertEqual(eff, {"CT_FEATURE_PING": 1, "CT_FEATURE_SCP": 0})
            self.assertEqual(features.format_summary(eff), "+ping -scp")
            self.assertIn("#define CT_FEATURE_PING 1", res.read_text(encoding="utf-8"))

            # T02: existing user file is never overwritten by ensure_local
            custom = b"#define CT_FEATURE_PING 0\n#define CT_FEATURE_SCP 1\n"
            loc.write_bytes(custom)
            self.assertFalse(features.ensure_local(ex, loc))
            self.assertEqual(loc.read_bytes(), custom)

            # T07: official defaults ignore local Features.h without modifying it
            eff, _ = features.resolve(ex, loc, res, use_defaults=True)
            self.assertEqual(eff, {"CT_FEATURE_PING": 1, "CT_FEATURE_SCP": 0})
            self.assertEqual(loc.read_bytes(), custom)

            # T03: missing key falls back to example default with note, local untouched
            partial = b"#define CT_FEATURE_PING 0\n"
            loc.write_bytes(partial)
            eff, notes = features.resolve(ex, loc, res)
            self.assertEqual(eff, {"CT_FEATURE_PING": 0, "CT_FEATURE_SCP": 0})
            self.assertTrue(any("CT_FEATURE_SCP" in n for n in notes))
            self.assertEqual(loc.read_bytes(), partial)

            # T04: invalid / duplicate / unknown / directive rejected with line info
            for bad in (
                "#define CT_FEATURE_PING 2\n",
                "#define CT_FEATURE_UNKNOWN 1\n",
                "#define CT_FEATURE_PING 1\n#define CT_FEATURE_PING 0\n",
                "#ifdef CT_FEATURE_PING\n#endif\n",
                "#include <stdio.h>\n",
                "garbage line\n",
            ):
                loc.write_text(bad, encoding="utf-8")
                with self.assertRaises(ValueError):
                    features.resolve(ex, loc, res)
