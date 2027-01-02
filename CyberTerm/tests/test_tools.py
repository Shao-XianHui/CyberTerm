"""No network, board, camera, or credentials needed."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch, MagicMock
import io

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ct
import firmware
import ssh_profile as ssh
from zipfile import ZipFile
import direct
import release
import json
import struct
from datetime import date
from types import SimpleNamespace


def sample(board="Mono", commit="a"*40, extra=b"", flags="10", version="V2.1", padding=0):
    data = bytearray(512 + padding)
    data[0:2] = bytes([233,1])
    data[12], data[23] = 9,1
    struct.pack_into("<II", data, 24, 0x3c000020, 472 + padding)
    data[32:36] = bytes.fromhex("3254cdab")
    data[176:208] = bytes.fromhex(ct.digest(b"elf"))
    tag = f"CTFW1|{version}|{board}|{commit}|0|{flags}".encode()+b"\0"+extra
    data[224:224+len(tag)] = tag
    checksum=0xef
    for value in data[32:504+padding]:
        checksum ^= value
    data[-1] = checksum
    return bytes(data)+bytes.fromhex(ct.digest(data))


class Tools(unittest.TestCase):
    def test_ssh_profiles(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(firmware, "LOCAL", Path(tmp)):
            archive = Path(tmp)/"downloads"/(ssh.PACKAGE+".zip")
            archive.parent.mkdir()
            with ZipFile(archive, "w") as z:
                for name in ssh.CONFIGS:
                    z.writestr(name, "#define DEBUG_CALLTRACE 1\n#define WITH_SERVER 1\n")
                z.writestr("library.properties", "fixture")
                for unit in ("bind", "server", "bind_config", "channels", "scp"):
                    z.writestr("src/"+unit+".c", "")
                z.writestr("src/session.c", "socket_t ssh_get_fd(ssh_session session) {\n  if (session == NULL) {")
            client, probe = ssh.profile("Client","Mono"), ssh.profile("Probe","Mono")
            self.assertRaisesRegex(RuntimeError, "checksum", ssh.verify, client, True)
            with patch.object(ssh, "SHA", firmware.digest(archive.read_bytes())):
                for spec in (client,probe):
                    ssh.verify(spec, True)
                    src = Path(tmp)/spec["library"]/"src"
                    self.assertFalse((src/"scp.c").exists())
                    self.assertEqual((src/"bind.c").exists(), spec["server"])
                    self.assertEqual("session->socket" in (src/"session.c").read_text(), spec["server"])
                    self.assertEqual("#define WITH_SERVER" in (src/"libssh_esp32_config.h").read_text(), spec["server"])
                (src/"bind.c").write_text("changed")
                self.assertRaisesRegex(RuntimeError, "Modified", ssh.verify, probe)
                (src/"scp.c").write_text("unexpected")
                self.assertRaisesRegex(RuntimeError, "source set", ssh.verify, probe)
                ssh.verify(client)
            self.assertEqual(len({ssh.profile(m,b)["directory"] for m in ("Client","Empty","Probe")
                                  for b in ("Mono","4.2C")}), 6)

    def test_ssh_map_and_headers(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder=Path(tmp)
            spec=ssh.profile("Client","Mono")
            lib="/.cyberterm/"+spec["library"]+"/src"
            db=folder/"compile_commands.json"
            rows=[dict(file="/sketch/Remote.cpp",arguments=["-I"+lib,"-DCT_RLCD_MONO=1"]),
                  dict(file=lib+"/channels.c",arguments=["-I"+lib])]
            db.write_text(json.dumps(rows))
            link=folder/"CyberTerm.ino.map"
            clean="0x0000 ssh_bind_accept_fd\nLinker script and memory map\n0x1000 ssh_connect\n"
            link.write_text(clean)
            ssh.audit_build(folder,spec)
            link.write_text(clean+"0x2000 ssh_bind_accept_fd\n")
            self.assertRaisesRegex(RuntimeError, "profile mismatch", ssh.audit_build,folder,spec)
            link.write_text(clean)
            rows[0]["arguments"].append("-I"+lib.replace("ssh-client","ssh-server"))
            db.write_text(json.dumps(rows))
            self.assertRaisesRegex(RuntimeError,"Mixed SSH headers",ssh.audit_build,folder,spec)

    def test_v14_budget(self):
        import release
        release.check_v14_budget(2_032_128, 93_836)
        with self.assertRaisesRegex(RuntimeError, "Image"):
            release.check_v14_budget(2_032_129, 89_368)
        with self.assertRaisesRegex(RuntimeError, "Static RAM"):
            release.check_v14_budget(1_935_360, 93_837)

    def test_offline_plan_has_no_lab_identifiers(self):
        app = sample("Mono", version="V2.6")
        with patch.object(ct, "application", return_value=app), patch("sys.stdout", new_callable=io.StringIO) as output:
            ct.main("plan")
        plan = output.getvalue()
        self.assertIn("0x10000", plan)
        self.assertIn("4 MiB ct_16m_ota4m_v1", plan)
        self.assertIn(ct.digest(app), plan)
        self.assertNotIn(ct.ID, plan)
        self.assertNotIn(ct.HOST, plan)

    def test_tricolor_plan_is_offline(self):
        app = sample("4.2C", version="V2.6")
        with patch.object(ct, "application", return_value=app) as read, patch("sys.stdout", new_callable=io.StringIO) as output:
            ct.main("plan-4.2c")
        read.assert_called_once_with(ct.BUILD_42C, tricolor=True)
        self.assertNotEqual(ct.BUILD_42C,ct.BUILD)
        self.assertIn("ST7306",output.getvalue())
        self.assertIn("4 MiB ct_16m_ota4m_v1",output.getvalue())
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
            part.write_bytes(bytes(3072))
            args=root/"flash_args"
            args.write_text("0x10000 CyberTerm.ino.bin")
            img=root/"CyberTerm.ino.bin"
            img.write_bytes(sample(extra=b"ST7306"))
            (root/"CyberTerm.ino.elf").write_bytes(b"elf")
            (root/"CyberTerm.ino.map").write_bytes(b"map")
            (root/"build.options.json").write_text(json.dumps({
                "fqbn": firmware.config("Mono")["fqbn"],
                "customBuildProperties":f"upload.maximum_size={firmware.APP},compiler.cpp.extra_flags=-DCT_RLCD_MONO=1 -DCT_USE_RESOLVED_FEATURES=1 -DCT_GIT_DIRTY=0 -DCT_GIT_REV="+"a"*40}))
            with patch.object(firmware,"PARTITION",ct.digest(bytes(3072))), \
                 patch.object(firmware,"PARTITIONS_CSV",root/"missing.csv"):
                _, meta=firmware.inspect(root,"Mono")
                options=root/"build.options.json"
                original=options.read_text()
                options.write_text(original.replace("-DCT_RLCD_MONO", "-DCT_SSH_STUDY=1 -DCT_RLCD_MONO"))
                self.assertRaisesRegex(RuntimeError,"SSH study",firmware.inspect,root,"Mono")
                firmware.inspect(root,"Mono",study=True)
                options.write_text(original)
                self.assertEqual(meta["partition_layout"], firmware.LAYOUT_VERSION)
                self.assertEqual(meta["capacity"], firmware.APP)
                self.assertRaises(OSError,ct.application,root)
                (root/"manifest.json").write_text(json.dumps(dict(meta,cli="cli",core="3.3.12",platform="platform")))
                self.assertEqual(ct.application(root),img.read_bytes())
                self.assertRaises(RuntimeError,ct.application,root,tricolor=True)
                with patch.object(firmware,"revision",return_value=("a"*40,True)):
                    self.assertRaises(RuntimeError,ct.application,root,current=True)
                with patch.object(firmware,"revision",return_value=("b"*40,False)):
                    self.assertRaises(RuntimeError,ct.application,root,current=True)
                args.write_text("0x0 CyberTerm.ino.bin")
                self.assertRaisesRegex(RuntimeError,"offset",firmware.inspect,root,"Mono")
                args.write_text("0x10000 CyberTerm.ino.bin")
                (root/"CyberTerm.ino.elf").write_bytes(b"unrelated")
                self.assertRaisesRegex(RuntimeError,"ELF",firmware.inspect,root,"Mono")
                (root/"CyberTerm.ino.elf").write_bytes(b"elf")
                for file in (img,part,args,root/"CyberTerm.ino.elf",root/"CyberTerm.ino.map",root/"build.options.json"):
                    original=file.read_bytes()
                    file.write_bytes(original+b" ")
                    self.assertRaises(RuntimeError,ct.application,root)
                    file.write_bytes(original)

    def test_target_identity(self):
        self.assertEqual(firmware.identity(sample("4.2C"),"4.2C")["board"],"4.2C")
        for bad in (sample("4.2C"), sample("invalid"), sample(extra=firmware.TAG), sample()[:-2], b"ST7306"):
            self.assertRaises(RuntimeError,firmware.identity,bad,"Mono")
        self.assertRaises(RuntimeError,ct.main,"flash")
        self.assertRaises(RuntimeError,ct.main,"flash","4.2C")

    def test_registered_port(self):
        p=SimpleNamespace(vid=0x303a,device="COM7",serial_number="01:02:03:04:05:06")
        serial="010203040506"
        self.assertEqual(direct.usb_port([p],serial,""),"COM7")
        self.assertEqual(direct.usb_port([p],serial,"com7"),"COM7")
        for ports, expected, requested in (([p,p],serial,""),([],serial,""),([p],serial,"COM8"),
                                           ([p],"000000000000",""),([p],"","")):
            self.assertRaises(RuntimeError,direct.usb_port,ports,expected,requested)

    def test_usb_layouts(self):
        mono, color, unified = b"M"*3072, b"C"*3072, b"U"*3072
        factory = b"F"*32768
        ota = bytearray(8192)
        ota[0]=1
        ota[24:32]=bytes.fromhex("ffffffff9a984347")
        ota[4120:4128]=b"\xff"*8
        with patch.object(firmware,"PARTITION",ct.digest(unified)), \
             patch.object(firmware,"LEGACY_MONO_PARTITION",ct.digest(mono)), \
             patch.object(firmware,"LEGACY_42C_PARTITION",ct.digest(color)), \
             patch.object(direct,"FACTORY_TABLE",ct.digest(color)), \
             patch.object(direct,"FACTORY_BOOT",ct.digest(factory)):
            # V2.6+ unified layout accepted for both Mono and 4.2C; legacy rejected with Migrate hint
            for version in ("V2.6", "V2.7", "V3.0"):
                for board, legacy in (("Mono", mono), ("4.2C", color)):
                    with self.subTest(version=version, board=board):
                        self.assertEqual(direct.layout(board, unified, ota, version), "app0")
                        self.assertRaisesRegex(RuntimeError, "Migrate", direct.layout, board, legacy, ota, version)
                        self.assertRaises(RuntimeError, direct.layout, board, unified, bytes(8192), version)
                        self.assertRaises(RuntimeError, direct.layout, board, unified, factory, version)
                        self.assertRaises(RuntimeError, direct.layout, board, bytes(3072), ota, version)
            # Historical <= V2.5 accepted only on legacy layouts; unified layout refuses downgrade
            self.assertEqual(direct.layout("Mono",mono,ota,"V2.5"),"app0")
            self.assertEqual(direct.layout("4.2C",color,factory,"V2.5"),"factory")
            self.assertRaisesRegex(RuntimeError,"refusing legacy",direct.layout,"Mono",unified,ota,"V2.5")
            self.assertRaisesRegex(RuntimeError,"refusing legacy",direct.layout,"4.2C",unified,factory,"V2.5")
            for args in (("Mono",color,ota,"V2.5"),("4.2C",mono,factory,"V2.5"),("4.2C",color,factory[:-1],"V2.5"),
                         ("Mono",mono,bytes(8192),"V2.5"),("4.2C",color[:-1],factory,"V2.5")):
                self.assertRaises(RuntimeError,direct.layout,*args)

    def test_usb_security(self):
        text="ESP32-S3\nMAC: 01:02:03:04:05:06\nSecure Boot: Disabled\nFlash Encryption: Disabled\nFlags: 0x00000000"
        direct.security(text,"010203040506")
        self.assertRaises(RuntimeError,direct.security,text,"010203040507")
        for field in ("Secure Boot","Flash Encryption","MAC","ESP32-S3","Flags"):
            self.assertRaises(RuntimeError,direct.security,text.replace(field,"other"),"010203040506")

    def test_usb_registration(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(firmware,"LOCAL",Path(tmp)):
            self.assertRaises(OSError,direct.registration,"4.2C")
            for path in direct.REGISTRATION.values():
                (Path(tmp)/path).write_text("01:02:03:04:05:06")
            self.assertRaises(RuntimeError,direct.registration,"4.2C")
            (Path(tmp)/"4.2c-usb.txt").write_text("112233445566")
            self.assertEqual(direct.registration("4.2C"),"112233445566")
            self.assertEqual(direct.registration("Mono"),"010203040506")

    def test_archived_candidate(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(release,"OUT",Path(tmp)), \
             patch.object(release,"check_table"), patch.object(firmware,"verified") as verify, \
             patch.object(firmware,"revision",return_value=("b"*40,False)), \
             patch.object(direct.subprocess,"run") as git:
            git.return_value.returncode=0
            app=sample("4.2C")
            verify.return_value=app,firmware.identity(app,"4.2C")
            image=Path(tmp)/"CyberTerm-V2.1-4.2C.bin"
            image.write_bytes(app)
            self.assertEqual(direct.source("4.2C","V2.1"),app)
            self.assertRaises(RuntimeError,direct.source,"4.2C","V2.2")
            git.return_value.returncode=1
            self.assertRaises(RuntimeError,direct.source,"4.2C","V2.1")
            git.return_value.returncode=0
            image.write_bytes(sample())
            self.assertRaises(RuntimeError,direct.source,"4.2C","V2.1")
            direct.source("4.2C",None)
            self.assertTrue(verify.call_args.kwargs["current"])

    def test_direct_lifecycle(self):
        import types
        serial=MagicMock()
        modules={"serial":serial,"serial.tools":serial.tools,"serial.tools.list_ports":serial.tools.list_ports}
        port=SimpleNamespace(vid=0x303a,device="COM9",serial_number="01:02:03:04:05:06")
        serial.tools.list_ports.comports.return_value=[port]
        table=b"C"*3072
        boot=b"B"*32768
        app=sample("4.2C")
        trace=[]
        def tool(cmd,**kwargs):
            action=cmd[cmd.index("--after")+2]
            trace.append(action)
            out=b""
            if action=="get-security-info":
                out=b"ESP32-S3\nMAC: 01:02:03:04:05:06\nSecure Boot: Disabled\nFlash Encryption: Disabled\nFlags: 0x00000000"
            elif action=="flash-id":
                out=b"Detected flash size: 16MB"
            elif action=="read-flash":
                offset=int(cmd[-3],16)
                size=int(cmd[-2],16)
                self.assertLessEqual(size,1024)
                Path(cmd[-1]).write_bytes((boot+table)[offset:offset+size])
            elif action in ("write-flash","verify-flash"):
                self.assertEqual(cmd[-2],"0x10000")
                self.assertEqual(Path(cmd[-1]).read_bytes(),app)
                out=b"Hash of data verified."
            else:
                self.fail(action)
            return types.SimpleNamespace(returncode=0,stdout=out)
        with tempfile.TemporaryDirectory() as tmp,patch.dict(sys.modules,modules), \
             patch.object(firmware,"LOCAL",Path(tmp)),patch.object(direct,"source",return_value=app), \
             patch.object(direct.time,"sleep"),patch.object(direct.subprocess,"run",side_effect=tool), \
             patch.object(direct,"FACTORY_BOOT",ct.digest(boot)),patch("sys.stdout",new_callable=io.StringIO):
            esp=Path(tmp)/"data/packages/esp32/tools/esptool_py/5.3.1/esptool.exe"
            esp.parent.mkdir(parents=True)
            esp.touch()
            (Path(tmp)/"4.2c-usb.txt").write_text(port.serial_number)
            self.assertRaises(RuntimeError,direct.deploy,"4.2C","COM8")
            serial.Serial.assert_not_called()
            self.assertRaisesRegex(RuntimeError,"partition",direct.deploy,"4.2C","COM9")
            self.assertNotIn("write-flash",trace)
            with patch.object(direct,"FACTORY_TABLE",ct.digest(table)):
                direct.deploy("4.2C","COM9")
            self.assertEqual(trace[-2:],["write-flash","verify-flash"])
            self.assertEqual(trace.count("write-flash"),1)

    def test_candidate_pair(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)/"build"
            root.mkdir()
            table=root/"README.md"
            old="|---|\n"+release.END+"\n"
            table.write_text(old)
            def verified(directory,board,current):
                self.assertTrue(current)
                return sample(board),{"features":{"CT_FEATURE_PING":1,"CT_FEATURE_SCP":0}}
            day=date(2026,12,28)
            with patch.object(firmware,"verified",side_effect=verified),patch.object(release,"build_metrics",return_value=(400,50)), \
                 patch.object(release.features,"parse_file",return_value={"CT_FEATURE_PING":1,"CT_FEATURE_SCP":0}):
                with patch.object(Path,"replace",side_effect=OSError("busy")):
                    self.assertRaises(OSError,release.stage_pair,root,"V2.1",day)
                self.assertEqual(list(root.glob("*.bin")),[])
                self.assertEqual(table.read_text(),old)
                release.stage_pair(root,"V2.1",day)
                release.check_table(root)
                self.assertRaises(RuntimeError,release.stage_pair,root,"V2.1.0",day)
            color=root/"CyberTerm-V2.1-4.2C.bin"
            color.write_bytes(sample("4.2C",flags="11"))
            self.assertRaisesRegex(RuntimeError,"companion",release.check_table,root)
            color.write_bytes(sample("Mono"))
            self.assertRaisesRegex(RuntimeError,"target mismatch",release.check_table,root)
            color.write_bytes(sample("4.2C","b"*40))
            self.assertRaises(RuntimeError,release.check_table,root)
            color.unlink()
            self.assertRaises(OSError,release.check_table,root)

    def test_publish_accepted_pair(self):
        day = date(2026,12,29)
        def pair(board, version="V2.1", padding=0):
            app = sample(board, version=version, padding=padding)
            return app, firmware.identity(app, board)
        builds = {"Mono": pair("Mono"), "4.2C": pair("4.2C", padding=16)}
        metrics = {"Mono": (400,50), "4.2C": (410,60)}
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(firmware, "verified", side_effect=lambda directory, board, **kw: builds[board]), \
             patch.object(release, "build_metrics", side_effect=lambda app, board: metrics[board]), \
             patch.object(release.features, "parse_file", return_value={"CT_FEATURE_PING":1,"CT_FEATURE_SCP":0}), \
             patch.object(release, "check_source") as source:
            root = Path(tmp)/"build"
            root.mkdir()
            table = root/"README.md"
            table.write_text("|---|\n"+release.END+"\nnotes\n", encoding="utf-8")
            publish = lambda: release.publish_pair(root, "V2.1", day)
            self.assertRaises(RuntimeError, publish)
            release.stage_pair(root, "V2.1", day)
            original = table.read_text(encoding="utf-8")
            self.assertRaises(RuntimeError, release.check_table, root, require_published=True)
            self.assertRaises(RuntimeError, release.publish_pair, root, "V2.2", day)
            table.write_text(original.replace("候选","正式",1), encoding="utf-8")
            self.assertRaisesRegex(RuntimeError, "companion", publish)
            table.write_text(original, encoding="utf-8")
            metrics["4.2C"] = (410,61)
            self.assertRaisesRegex(RuntimeError, "ELF resources", publish)
            metrics["4.2C"] = (410,60)
            builds["4.2C"] = pair("4.2C")
            self.assertRaisesRegex(RuntimeError, "Original build", publish)
            builds["4.2C"] = pair("4.2C", padding=16)
            with patch.object(Path,"replace",side_effect=OSError):
                self.assertRaises(OSError, publish)
            self.assertEqual(table.read_text(encoding="utf-8"), original)
            publish()
            source.assert_called_with("a"*40)
            doc, _, sizes = release.check_table(root, require_published=True)
            self.assertEqual(sizes, {"Mono":544,"4.2C":560})
            self.assertIn("8,388,048", doc)
            self.assertIn("| 400 | 50 |", doc)
            self.assertIn("| 410 | 60 |", doc)
            self.assertEqual(doc.count(") 正式 "), 2)
            self.assertTrue(doc.endswith("\nnotes\n"))
            self.assertRaises(RuntimeError, publish)
            for board, (app, _) in builds.items():
                self.assertEqual((root/f"CyberTerm-V2.1-{board}.bin").read_bytes(), app)
            builds.update({"Mono": pair("Mono","V2.2",16), "4.2C": pair("4.2C","V2.2")})
            release.stage_pair(root, "V2.2", day)
            release.publish_pair(root, "V2.2", day)
            doc, _, _ = release.check_table(root, require_published=True)
            self.assertIn("| 560 | +16 |", doc)
            self.assertIn("| 544 | -16 |", doc)

    def test_candidate_rejects_nondefault_before_staging(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            table=root/"README.md"
            old="|---|\n"+release.END+"\n"
            table.write_text(old)
            pair=sample(flags="00"),{"features":{"CT_FEATURE_PING":0,"CT_FEATURE_SCP":0}}
            with patch.object(firmware,"verified",return_value=pair),patch.object(release,"build_metrics") as metrics:
                self.assertRaisesRegex(RuntimeError,"default features",release.stage_pair,root,"V2.1",date.today())
                metrics.assert_not_called()
            self.assertEqual(list(root.glob("*.bin")),[])
            self.assertEqual(table.read_text(),old)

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

    def test_unified_partitions_csv_canonical(self):
        entries = firmware.parse_partitions_csv(firmware.PARTITIONS_CSV)
        self.assertEqual([e["name"] for e in entries], ["nvs", "otadata", "app0", "app1", "ffat", "coredump"])
        self.assertEqual(entries[2]["offset"], 0x10000)
        self.assertEqual(entries[2]["size"], 4 * 1024**2)
        self.assertEqual(entries[3]["offset"], 0x410000)
        self.assertEqual(entries[3]["size"], 4 * 1024**2)
        self.assertEqual(entries[-1]["offset"] + entries[-1]["size"], 16 * 1024**2)
        compiled = firmware.compile_partitions_csv(firmware.PARTITIONS_CSV)
        self.assertEqual(len(compiled), 3072)
        self.assertEqual(firmware.digest(compiled), firmware.PARTITION)

    def test_v26_release_4mb_budget_and_header_sync(self):
        day = date(2026, 12, 30)
        def pair(board, version, padding=0):
            app = sample(board, version=version, padding=padding)
            return app, firmware.identity(app, board)
        builds = {"Mono": pair("Mono", "V2.6"), "4.2C": pair("4.2C", "V2.6", 16)}
        metrics = {"Mono": (400, 50), "4.2C": (410, 60)}
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(firmware, "verified", side_effect=lambda directory, board, **kw: builds[board]), \
             patch.object(release, "build_metrics", side_effect=lambda app, board: metrics[board]), \
             patch.object(release.features, "parse_file", return_value={"CT_FEATURE_PING": 1, "CT_FEATURE_SCP": 0}), \
             patch.object(release, "check_source"):
            root = Path(tmp) / "build"
            root.mkdir()
            table = root / "README.md"
            table.write_text(
                "**当前正式版为 [V2.5](../docs/CHANGELOG.md)。** 每个版本同时提供 "
                "[Mono 黑白板](CyberTerm-V2.5-Mono.bin)和 [4.2C 三色板](CyberTerm-V2.5-4.2C.bin)两份键盘版应用。\n"
                "|---|\n" + release.END + "\n", encoding="utf-8")
            release.stage_pair(root, "V2.6", day)
            release.publish_pair(root, "V2.6", day)
            doc, _, _ = release.check_table(root, require_published=True)
            # Unified 4 MiB budget: 4,194,304 - 544 = 4,193,760; 4.2C has NO / 8 MiB factory column
            self.assertIn("4,193,760", doc)
            self.assertNotIn("8,388,", doc)
            self.assertIn("CyberTerm-V2.6-Mono.bin", doc.splitlines()[0])
            self.assertIn("CyberTerm-V2.6-4.2C.bin", doc.splitlines()[0])

    def test_migrate_classify_plan_and_backup_verify(self):
        import migrate
        mono_tbl = b"M" * 3072
        c42_tbl = b"C" * 3072
        uni_tbl = b"U" * 3072
        c42_boot = b"F" * 32768
        ota = bytearray(8192)
        ota[0] = 1
        ota[24:32] = bytes.fromhex("ffffffff9a984347")
        ota[4120:4128] = b"\xff" * 8
        with patch.object(firmware, "PARTITION", ct.digest(uni_tbl)), \
             patch.object(firmware, "LEGACY_MONO_PARTITION", ct.digest(mono_tbl)), \
             patch.object(firmware, "LEGACY_42C_PARTITION", ct.digest(c42_tbl)), \
             patch.object(firmware, "LEGACY_42C_BOOTLOADER", ct.digest(c42_boot)):
            st_mono = migrate.classify_layout("Mono", mono_tbl, None, ota)
            self.assertEqual(st_mono["state"], "legacy_mono")
            self.assertTrue(st_mono["preserve_nvs"])
            st_42c = migrate.classify_layout("4.2C", c42_tbl, c42_boot, bytes(8192))
            self.assertEqual(st_42c["state"], "legacy_42c")
            self.assertTrue(st_42c["factory_boot_verified"])
            self.assertFalse(st_42c["preserve_nvs"])
            st_uni = migrate.classify_layout("4.2C", uni_tbl, None, ota)
            self.assertEqual(st_uni["state"], "unified_v26")
            self.assertFalse(st_uni["needs_migration"])
            st_unk = migrate.classify_layout("Mono", b"?" * 3072, None, ota)
            self.assertEqual(st_unk["state"], "unknown")

            v26_mono = firmware.identity(sample("Mono", version="V2.6"), "Mono")
            v26_42c = firmware.identity(sample("4.2C", version="V2.6"), "4.2C")
            v25_mono = firmware.identity(sample("Mono", version="V2.5"), "Mono")

            # Mono plan preserves NVS in-place
            plan_m = migrate.migration_plan("Mono", st_mono, v26_mono)
            self.assertEqual(plan_m["erase_regions"], [])
            # 4.2C plan requires explicit ctbak confirmation and erases 0x9000..0xFFFF
            self.assertRaisesRegex(RuntimeError, "confirm-ctbak-backup", migrate.migration_plan, "4.2C", st_42c, v26_42c)
            plan_c = migrate.migration_plan("4.2C", st_42c, v26_42c, ctbak_confirmed=True)
            self.assertEqual(plan_c["erase_regions"], [(0x9000, 0x7000)])
            # Refusals: already unified, unknown layout, non-V2.6 target, unrecognized 4.2C bootloader
            self.assertRaisesRegex(RuntimeError, "FlashDirect", migrate.migration_plan, "4.2C", st_uni, v26_42c, ctbak_confirmed=True)
            self.assertRaisesRegex(RuntimeError, "Unrecognized", migrate.migration_plan, "Mono", st_unk, v26_mono)
            self.assertRaisesRegex(RuntimeError, "V2.6", migrate.migration_plan, "Mono", st_mono, v25_mono)
            st_42c_bad_boot = migrate.classify_layout("4.2C", c42_tbl, b"X" * 32768, bytes(8192))
            self.assertRaisesRegex(RuntimeError, "bootloader", migrate.migration_plan, "4.2C", st_42c_bad_boot, v26_42c, ctbak_confirmed=True)

        # Backup manifest verification (valid, wrong board, wrong serial, corrupt SHA256)
        with tempfile.TemporaryDirectory() as tmp, patch.object(firmware, "FLASH_SIZE", 4096):
            bdir = Path(tmp)
            img = b"\x55" * 4096
            (bdir / "full-flash-16MB.bin").write_bytes(img)
            manifest = {
                "board": "4.2C",
                "usb_serial": "AABBCCDDEEFF",
                "flash_size": 4096,
                "full_flash": {"file": "full-flash-16MB.bin", "size": 4096, "sha256": firmware.digest(img)},
            }
            (bdir / "backup-manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
            m, p = migrate.verify_backup_manifest(bdir, "4.2C", "AA:BB:CC:DD:EE:FF")
            self.assertEqual(p.name, "full-flash-16MB.bin")
            self.assertRaisesRegex(RuntimeError, "board", migrate.verify_backup_manifest, bdir, "Mono", "AABBCCDDEEFF")
            self.assertRaisesRegex(RuntimeError, "serial", migrate.verify_backup_manifest, bdir, "4.2C", "001122334455")
            (bdir / "full-flash-16MB.bin").write_bytes(b"\x00" * 4096)
            self.assertRaisesRegex(RuntimeError, "SHA256", migrate.verify_backup_manifest, bdir, "4.2C", "AABBCCDDEEFF")

    def test_v31_sshd_profile_and_identity(self):
        import ssh_profile
        app_v31 = sample("Mono", version="V3.1", flags="111")
        meta = firmware.identity(app_v31, "Mono")
        self.assertEqual(meta["version"], "V3.1")
        self.assertEqual(meta["features"], {"CT_FEATURE_PING": 1, "CT_FEATURE_SCP": 1, "CT_FEATURE_SSHD": 1})
        app_off = sample("4.2C", version="V3.1", flags="110")
        meta_off = firmware.identity(app_off, "4.2C")
        self.assertEqual(meta_off["features"]["CT_FEATURE_SSHD"], 0)
        srv = ssh_profile.profile("Server", "Mono")
        self.assertTrue(srv["server"] and not srv["study"])
        self.assertEqual(srv["directory"], "CyberTerm")
        self.assertIn("ssh-server-r", srv["library"])

    def test_v32_tunnel_feature_dependency_and_identity(self):
        import features
        app_v32 = sample("Mono", version="V3.2", flags="1111")
        meta = firmware.identity(app_v32, "Mono")
        self.assertEqual(meta["version"], "V3.2")
        self.assertEqual(meta["features"], {
            "CT_FEATURE_PING": 1, "CT_FEATURE_SCP": 1,
            "CT_FEATURE_SSHD": 1, "CT_FEATURE_TUNNEL": 1
        })
        # Illegal combination: sshd=0, tunnel=1 must raise ValueError
        self.assertRaisesRegex(
            ValueError, "CT_FEATURE_SSHD",
            features.resolve, resolved=None, use_defaults=True,
            overrides=["CT_FEATURE_SSHD=0", "CT_FEATURE_TUNNEL=1"], init_missing=False
        )
        # Valid combinations: 0/0, 1/0, 1/1
        for sshd_v, tun_v in ((0, 0), (1, 0), (1, 1)):
            eff, _ = features.resolve(
                resolved=None, use_defaults=True,
                overrides=[f"CT_FEATURE_SSHD={sshd_v}", f"CT_FEATURE_TUNNEL={tun_v}"],
                init_missing=False
            )
            self.assertEqual(eff["CT_FEATURE_SSHD"], sshd_v)
            self.assertEqual(eff["CT_FEATURE_TUNNEL"], tun_v)

    def test_build_info_header_inspect_and_feature_mtime(self):
        import features
        import os
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            # 1. features.resolve preserves mtime when output content is unchanged
            ex = root / "Features.h.example"
            ex.write_text("#define CT_FEATURE_PING 1\n", encoding="utf-8")
            out = root / "gen" / "FeatureResolved.h"
            features.resolve(ex, root / "missing.h", out, use_defaults=True)
            os.utime(out, (1_700_000_000, 1_700_000_000))
            features.resolve(ex, root / "missing.h", out, use_defaults=True)
            self.assertEqual(int(out.stat().st_mtime), 1_700_000_000)

            # 2. firmware.inspect accepts cache-stable -DCT_USE_BUILD_INFO=1 without git hash in build.options.json
            part = root / "CyberTerm.ino.partitions.bin"
            part.write_bytes(bytes(3072))
            (root / "flash_args").write_text("0x10000 CyberTerm.ino.bin")
            (root / "CyberTerm.ino.bin").write_bytes(sample("Mono"))
            (root / "CyberTerm.ino.elf").write_bytes(b"elf")
            (root / "CyberTerm.ino.map").write_bytes(b"map")
            (root / "build.options.json").write_text(json.dumps({
                "fqbn": firmware.config("Mono")["fqbn"],
                "customBuildProperties": f"upload.maximum_size={firmware.APP},compiler.cpp.extra_flags=-DCT_USE_RESOLVED_FEATURES=1 -DCT_USE_BUILD_INFO=1 -DCT_RLCD_MONO=1 -IZ:/gen"
            }))
            with patch.object(firmware, "PARTITION", ct.digest(bytes(3072))), \
                 patch.object(firmware, "PARTITIONS_CSV", root / "missing.csv"):
                _, meta = firmware.inspect(root, "Mono")
                self.assertEqual(meta["commit"], "a" * 40)
                self.assertFalse(meta["dirty"])

    def test_dev_direct_flash_keeps_identity_guard_and_single_write(self):
        import types
        serial = MagicMock()
        modules = {"serial": serial, "serial.tools": serial.tools, "serial.tools.list_ports": serial.tools.list_ports}
        port = SimpleNamespace(vid=0x303a, device="COM9", serial_number="01:02:03:04:05:06")
        serial.tools.list_ports.comports.return_value = [port]
        app = sample("Mono")
        trace = []
        def tool(cmd, **kwargs):
            action = cmd[cmd.index("--after") + 2]
            trace.append(action)
            self.assertEqual(action, "write-flash")
            self.assertEqual(cmd[-2], "0x10000")
            self.assertEqual(Path(cmd[-1]).read_bytes(), app)
            return types.SimpleNamespace(returncode=0, stdout=b"Hash of data verified.")
        with tempfile.TemporaryDirectory() as tmp, patch.dict(sys.modules, modules), \
             patch.object(firmware, "LOCAL", Path(tmp)), \
             patch.object(direct, "source", return_value=app) as src_mock, \
             patch.object(direct.time, "sleep"), \
             patch.object(direct.subprocess, "run", side_effect=tool), \
             patch("sys.stdout", new_callable=io.StringIO):
            esp = Path(tmp) / "data/packages/esp32/tools/esptool_py/5.3.1/esptool.exe"
            esp.parent.mkdir(parents=True)
            esp.touch()
            (Path(tmp) / "mono-usb.txt").write_text(port.serial_number)
            # Candidate cannot combine with dev=True
            self.assertRaisesRegex(RuntimeError, "Archived candidate", direct.deploy, "Mono", "COM9", "V3.2", dev=True)
            # Wrong COM port still rejected before touching serial
            self.assertRaises(RuntimeError, direct.deploy, "Mono", "COM8", dev=True)
            serial.Serial.assert_not_called()
            # Valid dev flash runs a single write-flash at 0x10000 with allow_dirty=True
            direct.deploy("Mono", "COM9", dev=True)
            src_mock.assert_called_with("Mono", None, allow_dirty=True)
            self.assertEqual(trace, ["write-flash"])
