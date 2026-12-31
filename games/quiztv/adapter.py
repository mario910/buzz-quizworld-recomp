"""Quiz TV source qualification for the reviewed probe."""

MANIFEST = "probe.json"


def identify_source(family, report):
    if family != "quiztv-100":
        raise ValueError(f"Unknown Quiz TV adapter {family}")
    if (report["elf_sha256"] != "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9"
            or report.get("title_id", "BCES00305") != "BCES00305"):
        raise ValueError("Expected Quiz TV BCES00305 1.00")
    return "BCES00305"
