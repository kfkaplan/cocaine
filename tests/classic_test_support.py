import struct


def fork(code1_attributes=0, code1_body=None, extra=(), cursors=(), windows=(),
         menus=(), menu_bars=(), palettes=(), pictures=(), color_tables=(), color_cursors=(),
         pixel_patterns=()):
    code0 = struct.pack(">IIIIHHHH", 128, 32, 8, 32, 0, 0x3f3c, 1, 0xa9f0)
    code1 = struct.pack(">HH", 0, 1) + (code1_body or struct.pack(">H", 0xa9f4))
    groups = [(b"CODE", [(0, code0, 0), (1, code1, code1_attributes)])]
    if extra:
        groups.append((b"DATA", extra))
    if cursors:
        groups.append((b"CURS", cursors))
    if color_cursors:
        groups.append((b"crsr", color_cursors))
    if windows:
        groups.append((b"WIND", windows))
    if menus:
        groups.append((b"MENU", menus))
    if menu_bars:
        groups.append((b"MBAR", menu_bars))
    if palettes:
        groups.append((b"pltt", palettes))
    if pictures:
        groups.append((b"PICT", pictures))
    if color_tables:
        groups.append((b"clut", color_tables))
    if pixel_patterns:
        groups.append((b"ppat", pixel_patterns))
    data = bytearray()
    references = []
    for _, entries in groups:
        refs = []
        for resource_id, contents, attributes in entries:
            refs.append((resource_id, (attributes << 24) | len(data)))
            data.extend(struct.pack(">I", len(contents)) + contents)
        references.append(refs)
    data_offset = 256
    map_offset = data_offset + len(data)
    ref_offset = 2 + len(groups) * 8
    resource_map = bytearray(28 + ref_offset + sum(len(refs) * 12 for refs in references))
    struct.pack_into(">HHH", resource_map, 24, 28, len(resource_map), len(groups) - 1)
    for index, ((resource_type, entries), refs) in enumerate(zip(groups, references)):
        struct.pack_into(">4sHH", resource_map, 30 + index * 8,
                         resource_type, len(entries) - 1, ref_offset)
        for resource_id, offset_and_attributes in refs:
            struct.pack_into(">HHI", resource_map, 28 + ref_offset,
                             resource_id, 0xffff, offset_and_attributes)
            ref_offset += 12
    header = struct.pack(">IIII", data_offset, map_offset, len(data), len(resource_map))
    resource_map[:16] = header
    return header + bytes(data_offset - len(header)) + data + resource_map
