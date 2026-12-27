"""Virtual eFuses only. Use a disposable key and a fresh simulator."""
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import secrets
import espefuse
from factory import burn_args, preflight, FLAGS

with TemporaryDirectory() as tmp:
    key=Path(tmp)/"test.key"
    key.write_bytes(secrets.token_bytes(32))
    report=Path(tmp)/"state.json"
    sim=["--chip","esp32s3","--virt","--path-efuse-file",str(Path(tmp)/"state.bin")]
    summary=["summary","--format","json","--file",str(report)]
    espefuse.main(sim + summary)
    preflight(json.loads(report.read_text()))
    espefuse.main(sim + ["--do-not-confirm",*burn_args(key)])
    espefuse.main(sim + summary)
    state=json.loads(report.read_text())
    assert state["SPI_BOOT_CRYPT_CNT"]["raw_value"]=="0x7"
    assert state["KEY_PURPOSE_0"]["value"]=="XTS_AES_128_KEY"
    assert not state["BLOCK_KEY0"]["readable"] and not state["BLOCK_KEY0"]["writeable"]
    assert not state["DIS_ICACHE"]["writeable"]
    assert all(int(state[name]["raw_value"],16)==1 for name in FLAGS)
    # Release must retain ROM download over the board's USB serial interface.
    assert int(state["ENABLE_SECURITY_DOWNLOAD"]["raw_value"],16)==1
    assert int(state["DIS_DOWNLOAD_MANUAL_ENCRYPT"]["raw_value"],16)==1
    for name in ("DIS_DOWNLOAD_MODE","DIS_USB_SERIAL_JTAG_DOWNLOAD_MODE",
                 "DIS_USB_SERIAL_JTAG","SECURE_BOOT_EN"):
        assert int(state[name]["raw_value"],16)==0, name
    print("Release virtual eFuses: secure ROM download and USB serial retained")
    try:
        preflight(state)
    except ValueError:
        print("Virtual provisioning passed, repeat provisioning rejected")
    else:
        raise AssertionError("repeat provisioning accepted")
