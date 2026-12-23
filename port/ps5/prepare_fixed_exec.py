#!/usr/bin/env python3
"""Patch the pinned PS5 native converter to preserve BT4's required fixed VA."""
from __future__ import annotations

import pathlib
import sys


def replace_once(path: pathlib.Path, old: str, new: str) -> None:
    text = path.read_text()
    if new in text:
        return
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"unsupported PS5 converter source at {path}: expected one anchor, found {count}")
    path.write_text(text.replace(old, new, 1))


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: prepare_fixed_exec.py <PS5_Vulkan source tree>")
    native = pathlib.Path(sys.argv[1]).resolve() / "tooling/native"
    replace_once(
        native / "elf_object.hpp",
        "struct Image\n{\n    std::string origin;",
        "struct Image\n{\n    std::string origin;\n    std::uint16_t type{};",
    )
    replace_once(
        native / "elf_object.cpp",
        '    require(u16(data, 0x10) == 3, "link output is not an ELF shared image: " + origin);\n'
        '    const ParsedSections parsed = sections(data);\n'
        '    Image image;\n'
        '    image.origin = std::move(origin);',
        '    const std::uint16_t type = u16(data, 0x10);\n'
        '    require(type == 2 || type == 3, "link output is not an ELF executable image: " + origin);\n'
        '    const ParsedSections parsed = sections(data);\n'
        '    Image image;\n'
        '    image.origin = std::move(origin);\n'
        '    image.type = type;',
    )
    writer = native / "sce_module_writer.cpp"
    replace_once(
        writer,
        "constexpr std::uint16_t kTypeDynamicExecutable = 0xfe10;",
        "constexpr std::uint16_t kTypeFixedExecutable = 0xfe00;\n"
        "constexpr std::uint16_t kTypeDynamicExecutable = 0xfe10;",
    )
    replace_once(
        writer,
        "void write_elf_header(std::span<std::uint8_t> output, std::uint64_t entry)",
        "void write_elf_header(std::span<std::uint8_t> output, std::uint64_t entry,\n"
        "                      std::uint16_t executable_type)",
    )
    replace_once(
        writer,
        "    write_u16(output, 0x10, kTypeDynamicExecutable);",
        "    write_u16(output, 0x10, executable_type);",
    )
    replace_once(
        writer,
        '    require(text.executable() && text.address == 0 && text.file_offset >= kPage,\n'
        '            "LLVM text layout is incompatible with the PS5 converter");',
        '    require(text.executable() &&\n'
        '                ((image.type == 3 && text.address == 0) ||\n'
        '                 (image.type == 2 && text.address >= 0x20000000 && text.address <= 0xffffffff)) &&\n'
        '                text.file_offset >= kPage,\n'
        '            "LLVM text layout is incompatible with the PS5 converter");',
    )
    replace_once(
        writer,
        "    write_elf_header(output, image.entry);",
        "    write_elf_header(output, image.entry,\n"
        "                     image.type == 2 ? kTypeFixedExecutable : kTypeDynamicExecutable);",
    )
    replace_once(
        writer,
        "    std::vector<Import> imports;\n"
        "    std::vector<const Stub *> module_order;",
        "    // Whole-archive RADV has weak references for optional Vulkan entry\n"
        "    // points. They need no PS5 import when no relocation uses them.\n"
        "    std::vector<bool> referenced_symbols(image.dynamic_symbols.size(), false);\n"
        "    for (const char *name : {\".rela.dyn\", \".rela.plt\"})\n"
        "    {\n"
        "        for (const DynamicRelocation &relocation :\n"
        "             read_relocations(optional_section(image, name)))\n"
        "        {\n"
        "            const std::size_t index = static_cast<std::size_t>(relocation.info >> 32);\n"
        "            require(index < referenced_symbols.size(), \"invalid relocation symbol index\");\n"
        "            referenced_symbols[index] = true;\n"
        "        }\n"
        "    }\n"
        "    std::vector<Import> imports;\n"
        "    std::vector<const Stub *> module_order;",
    )
    replace_once(
        writer,
        '        require(provider != nullptr, "no public SDK stub exports required symbol " + symbol.name);',
        '        if (provider == nullptr && symbol.weak() && !referenced_symbols[i])\n'
        '            continue;\n'
        '        require(provider != nullptr, "no public SDK stub exports required symbol " + symbol.name);',
    )
    replace_once(
        writer,
        "        {kProgramLoad, kFlagExecute, text.file_offset, 0, text_end, text_end, kPage},",
        "        {kProgramLoad, kFlagExecute, text.file_offset, text.address, text_end - text.address,\n"
        "         text_end - text.address, kPage},",
    )
    print("PS5 converter supports fixed-address ET_EXEC and emits ET_SCE_EXEC for BT4.")


if __name__ == "__main__":
    main()
