"""Bounded reader and writer for the legacy Apple flattened device-tree format.

This preserves node and property order without interpreting firmware-specific
values. It is separate from the PinePhone's FDT format.
"""
from dataclasses import dataclass
import struct

MAX_TREE_BYTES = 1024 * 1024
MAX_NODES = 4096
MAX_PROPERTIES = 16384
MAX_DEPTH = 64


@dataclass(frozen=True)
class AppleTreeNode:
    properties: tuple[tuple[str, bytes], ...]
    children: tuple['AppleTreeNode', ...]

    def walk(self):
        yield self
        for child in self.children:
            yield from child.walk()

    def property_u32(self, name):
        value = self.property(name)
        if len(value) != 4:
            raise ValueError(f'{name} is not a 32-bit value')
        return struct.unpack('<I', value)[0]

    def property(self, name):
        matches = [value for key, value in self.properties if key == name]
        if not matches:
            raise KeyError(name)
        if len(matches) != 1:
            raise ValueError(f'{name} appears more than once')
        return matches[0]


def parse_apple_tree(data):
    """Parse one complete legacy tree; reject unsupported flags and ambiguity."""
    if not 8 <= len(data) <= MAX_TREE_BYTES:
        raise ValueError('Apple device-tree size is outside the supported bound')
    totals = {'nodes': 0, 'properties': 0}

    def node_at(offset, depth):
        if depth > MAX_DEPTH or offset + 8 > len(data):
            raise ValueError('Apple device-tree nesting or header is invalid')
        count, children_count = struct.unpack_from('<II', data, offset)
        offset += 8
        totals['nodes'] += 1
        totals['properties'] += count
        if (count > 1024 or children_count > MAX_NODES or
                totals['nodes'] > MAX_NODES or
                totals['properties'] > MAX_PROPERTIES):
            raise ValueError('Apple device-tree count exceeds the supported bound')
        properties = []
        for _ in range(count):
            if offset + 36 > len(data):
                raise ValueError('Truncated Apple device-tree property header')
            name_bytes = data[offset:offset + 32].split(b'\0', 1)[0]
            try:
                name = name_bytes.decode('ascii')
            except UnicodeDecodeError as error:
                raise ValueError('Non-ASCII Apple device-tree property name') from error
            size = struct.unpack_from('<I', data, offset + 32)[0]
            offset += 36
            if not name or size & 0x80000000:
                raise ValueError('Empty or unsupported Apple device-tree property')
            padded = (size + 3) & ~3
            if offset + padded > len(data):
                raise ValueError('Truncated Apple device-tree property value')
            properties.append((name, bytes(data[offset:offset + size])))
            offset += padded
        children = []
        for _ in range(children_count):
            child, offset = node_at(offset, depth + 1)
            children.append(child)
        return AppleTreeNode(tuple(properties), tuple(children)), offset

    root, end = node_at(0, 0)
    if end != len(data):
        raise ValueError('Trailing data after Apple device tree')
    return root


def serialize_apple_tree(root):
    """Encode a tree with zero padding, rejecting unsupported sizes and cycles.

    Parsing and serializing a tree with nonzero input padding can change its
    byte representation. Callers must retain their original input separately.
    """
    output = bytearray()
    totals = {'nodes': 0, 'properties': 0}
    active = set()

    def append(data):
        if len(output) + len(data) > MAX_TREE_BYTES:
            raise ValueError('Apple device-tree size exceeds the supported bound')
        output.extend(data)

    def encode_node(node, depth):
        if not isinstance(node, AppleTreeNode) or depth > MAX_DEPTH:
            raise ValueError('Apple device-tree node or nesting is invalid')
        identity = id(node)
        if identity in active:
            raise ValueError('Apple device-tree contains a cycle')
        active.add(identity)
        try:
            count, child_count = len(node.properties), len(node.children)
            totals['nodes'] += 1
            totals['properties'] += count
            if (count > 1024 or child_count > MAX_NODES or
                    totals['nodes'] > MAX_NODES or
                    totals['properties'] > MAX_PROPERTIES):
                raise ValueError('Apple device-tree count exceeds the supported bound')
            append(struct.pack('<II', count, child_count))
            for name, value in node.properties:
                if not isinstance(name, str) or not isinstance(value, bytes):
                    raise ValueError('Apple device-tree property type is invalid')
                try:
                    encoded = name.encode('ascii')
                except UnicodeEncodeError as error:
                    raise ValueError('Non-ASCII Apple device-tree property name') from error
                if not encoded or len(encoded) > 32 or b'\0' in encoded:
                    raise ValueError('Apple device-tree property name is invalid')
                append(encoded.ljust(32, b'\0') + struct.pack('<I', len(value)))
                append(value)
                append(bytes(-len(value) % 4))
            for child in node.children:
                encode_node(child, depth + 1)
        finally:
            active.remove(identity)

    encode_node(root, 0)
    return bytes(output)


def replace_apple_property(root, path, name, value):
    """Return a copy with one existing property replaced at a unique name path."""
    if not path or not isinstance(value, bytes):
        raise ValueError('A nonempty node path and bytes value are required')

    def node_name(node):
        return node.property('name').split(b'\0', 1)[0].decode('ascii')

    if node_name(root) != path[0]:
        raise KeyError(path[0])

    def visit(node, remaining):
        if not remaining:
            matches = [index for index, (key, _) in enumerate(node.properties)
                       if key == name]
            if len(matches) != 1:
                raise ValueError('Target property must occur exactly once')
            properties = list(node.properties)
            properties[matches[0]] = (name, value)
            return AppleTreeNode(tuple(properties), node.children)
        matches = [index for index, child in enumerate(node.children)
                   if node_name(child) == remaining[0]]
        if len(matches) != 1:
            raise ValueError('Target node must occur exactly once')
        children = list(node.children)
        index = matches[0]
        children[index] = visit(children[index], remaining[1:])
        return AppleTreeNode(node.properties, tuple(children))

    return visit(root, path[1:])


def replace_apple_property_bytes(data, path, name, value):
    """Replace one equal-length value while preserving every other input byte.

    This is for a private work copy of a parsed tree. It never changes the
    original input, property widths, order, name fields or padding bytes.
    """
    parse_apple_tree(data)
    if not path or not isinstance(name, str) or not isinstance(value, bytes):
        raise ValueError('A node path, property name and bytes value are required')
    targets = []
    matched_nodes = 0

    def visit(offset, parent_path):
        nonlocal matched_nodes
        count, child_count = struct.unpack_from('<II', data, offset)
        offset += 8
        properties = []
        for _ in range(count):
            key = data[offset:offset + 32].split(b'\0', 1)[0].decode('ascii')
            size = struct.unpack_from('<I', data, offset + 32)[0]
            start = offset + 36
            properties.append((key, data[start:start + size], start, size))
            offset = start + ((size + 3) & ~3)
        node_names = [content for key, content, _, _ in properties if key == 'name']
        if len(node_names) == 1:
            node_name = node_names[0].split(b'\0', 1)[0].decode('ascii')
            current_path = parent_path + (node_name,)
            if current_path == tuple(path):
                matched_nodes += 1
                targets.extend((start, size) for key, _, start, size in properties
                               if key == name)
        else:
            current_path = parent_path + (None,)
        for _ in range(child_count):
            offset = visit(offset, current_path)
        return offset

    visit(0, ())
    if matched_nodes != 1 or len(targets) != 1:
        raise ValueError('Target node and property must occur exactly once')
    start, size = targets[0]
    if len(value) != size:
        raise ValueError('Replacement must preserve property length')
    changed = bytearray(data)
    changed[start:start + size] = value
    return bytes(changed)


def remove_apple_property_bytes(data, path, name):
    """Remove one unambiguous property, preserving all remaining raw bytes.

    Only its node's property count and the property's padded record change.
    This does not repair dependencies or imply that removal is appropriate.
    """
    parse_apple_tree(data)
    if (not isinstance(path, (tuple, list)) or not path or
            any(not isinstance(part, str) or not part for part in path) or
            not isinstance(name, str) or not name or name == 'name'):
        raise ValueError('A node path and non-name property are required')
    targets = []
    matched_nodes = 0

    def visit(offset, parent_path):
        nonlocal matched_nodes
        node_start = offset
        count, child_count = struct.unpack_from('<II', data, offset)
        offset += 8
        properties = []
        for _ in range(count):
            start = offset
            key = data[start:start + 32].split(b'\0', 1)[0].decode('ascii')
            size = struct.unpack_from('<I', data, start + 32)[0]
            value_start = start + 36
            offset = value_start + ((size + 3) & ~3)
            properties.append((key, data[value_start:value_start + size],
                               start, offset))
        names = [value for key, value, _, _ in properties if key == 'name']
        current_path = parent_path + (
            names[0].split(b'\0', 1)[0].decode('ascii')
            if len(names) == 1 else None,)
        if current_path == tuple(path):
            matched_nodes += 1
            targets.extend((node_start, count, start, end)
                           for key, _, start, end in properties if key == name)
        for _ in range(child_count):
            offset = visit(offset, current_path)
        return offset

    visit(0, ())
    if matched_nodes != 1 or len(targets) != 1:
        raise ValueError('Target node and property must occur exactly once')
    node_start, count, start, end = targets[0]
    changed = bytearray(data)
    struct.pack_into('<I', changed, node_start, count - 1)
    del changed[start:end]
    result = bytes(changed)
    parse_apple_tree(result)
    return result


def add_apple_property_bytes(data, path, name, value):
    """Append one property before a node's children without rewriting raw records.

    Existing property names, values, and their padding retain their exact bytes.
    Only the selected node's property count and the new record differ.
    """
    if not isinstance(data, (bytes, bytearray)):
        raise ValueError('Apple device-tree input must be bytes')
    root = parse_apple_tree(data)
    if (not isinstance(path, (tuple, list)) or not path or
            any(not isinstance(part, str) or not part or '\0' in part
                for part in path) or
            not isinstance(name, str) or not isinstance(value, bytes) or
            name == 'name'):
        raise ValueError('A node path, non-name property and bytes value are required')
    try:
        encoded = name.encode('ascii')
        for part in path:
            part.encode('ascii')
    except UnicodeEncodeError as error:
        raise ValueError('Apple device-tree path or property name is not ASCII') from error
    if not encoded or len(encoded) > 32 or b'\0' in encoded:
        raise ValueError('Apple device-tree property name is invalid')
    padded_size = (len(value) + 3) & ~3
    if (len(value) & 0x80000000 or
            len(data) + 36 + padded_size > MAX_TREE_BYTES):
        raise ValueError('Apple device-tree property size exceeds the supported bound')
    if sum(len(node.properties) for node in root.walk()) >= MAX_PROPERTIES:
        raise ValueError('Apple device-tree property count exceeds the supported bound')

    matches = []
    target_path = tuple(path)

    def visit(offset, parent_path):
        node_start = offset
        count, child_count = struct.unpack_from('<II', data, offset)
        offset += 8
        properties = []
        for _ in range(count):
            key = data[offset:offset + 32].split(b'\0', 1)[0].decode('ascii')
            size = struct.unpack_from('<I', data, offset + 32)[0]
            value_start = offset + 36
            properties.append((key, data[value_start:value_start + size]))
            offset = value_start + ((size + 3) & ~3)
        insertion_offset = offset
        names = [content for key, content in properties if key == 'name']
        current_path = parent_path + (
            names[0].split(b'\0', 1)[0].decode('ascii')
            if len(names) == 1 else None,)
        if current_path == target_path:
            matches.append((node_start, count, insertion_offset,
                            any(key == name for key, _ in properties)))
        for _ in range(child_count):
            offset = visit(offset, current_path)
        return offset

    visit(0, ())
    if len(matches) != 1:
        raise ValueError('Target node must occur exactly once')
    node_start, count, insertion_offset, exists = matches[0]
    if exists:
        raise ValueError('Target property already exists')
    if count >= 1024:
        raise ValueError('Apple device-tree property count exceeds the supported bound')
    record = (encoded.ljust(32, b'\0') + struct.pack('<I', len(value)) +
              value + bytes(-len(value) % 4))
    changed = bytearray(data)
    struct.pack_into('<I', changed, node_start, count + 1)
    changed[insertion_offset:insertion_offset] = record
    result = bytes(changed)
    parse_apple_tree(result)
    return result


def add_apple_child_bytes(data, parent_path, child):
    """Append one uniquely named child while retaining every existing raw byte.

    Only the parent's child count changes. The new node uses canonical zero
    padding; existing nodes and their possibly noncanonical padding are copied.
    This is a structural edit, not a dependency or device-compatibility check.
    """
    if not isinstance(data, (bytes, bytearray)):
        raise ValueError('Apple device-tree input must be bytes')
    parse_apple_tree(data)
    if (not isinstance(parent_path, (tuple, list)) or not parent_path or
            any(not isinstance(part, str) or not part or '\0' in part
                for part in parent_path) or
            not isinstance(child, AppleTreeNode)):
        raise ValueError('A parent path and AppleTreeNode child are required')
    try:
        for part in parent_path:
            part.encode('ascii')
        name_value = child.property('name')
        child_name = name_value.split(b'\0', 1)[0].decode('ascii')
    except (KeyError, UnicodeDecodeError, UnicodeEncodeError) as error:
        raise ValueError('The child and parent path need ASCII names') from error
    if (not child_name or '/' in child_name or b'\0' not in name_value):
        raise ValueError('The child needs a terminated, nonempty name')
    encoded_child = serialize_apple_tree(child)
    if len(data) + len(encoded_child) > MAX_TREE_BYTES:
        raise ValueError('Apple device-tree size exceeds the supported bound')

    matches = []
    target_path = tuple(parent_path)

    def visit(offset, path):
        start = offset
        count, child_count = struct.unpack_from('<II', data, offset)
        offset += 8
        properties = []
        for _ in range(count):
            key = data[offset:offset + 32].split(b'\0', 1)[0].decode('ascii')
            size = struct.unpack_from('<I', data, offset + 32)[0]
            value_start = offset + 36
            properties.append((key, data[value_start:value_start + size]))
            offset = value_start + ((size + 3) & ~3)
        names = [value for key, value in properties if key == 'name']
        current_path = path + (
            names[0].split(b'\0', 1)[0].decode('ascii')
            if len(names) == 1 else None,)
        children = []
        for _ in range(child_count):
            child_start = offset
            offset, child_path = visit(offset, current_path)
            children.append(child_path[-1])
        if current_path == target_path:
            matches.append((start + 4, child_count, offset, children))
        return offset, current_path

    visit(0, ())
    if len(matches) != 1:
        raise ValueError('Parent node must occur exactly once')
    count_offset, child_count, insertion_offset, child_names = matches[0]
    if child_count >= MAX_NODES or child_name in child_names:
        raise ValueError('Child count limit or duplicate child name')
    changed = bytearray(data)
    struct.pack_into('<I', changed, count_offset, child_count + 1)
    changed[insertion_offset:insertion_offset] = encoded_child
    result = bytes(changed)
    parse_apple_tree(result)
    return result


def remove_apple_subtree_bytes(data, path, selector=None):
    """Remove one named child from a private tree copy, preserving other bytes.

    Only the immediate parent's child count and the selected child's byte span
    change. A property selector can disambiguate equal-name siblings. The root
    cannot be removed and an ambiguous selection is rejected.
    """
    parse_apple_tree(data)
    if (not isinstance(path, (tuple, list)) or len(path) < 2 or
            any(not isinstance(part, str) or not part for part in path)):
        raise ValueError('A non-root node path is required')
    if (selector is not None and
            (not isinstance(selector, (tuple, list)) or len(selector) != 2 or
             not isinstance(selector[0], str) or not selector[0] or
             not isinstance(selector[1], bytes))):
        raise ValueError('Selector must be a property name and exact bytes')
    target = tuple(path)
    matches = []

    def visit(offset, parent_path, parent_count_offset=None, parent_count=None):
        start = offset
        count, child_count = struct.unpack_from('<II', data, offset)
        offset += 8
        properties = []
        for _ in range(count):
            key = data[offset:offset + 32].split(b'\0', 1)[0].decode('ascii')
            size = struct.unpack_from('<I', data, offset + 32)[0]
            value_start = offset + 36
            properties.append((key, data[value_start:value_start + size]))
            offset = value_start + ((size + 3) & ~3)
        names = [value for key, value in properties if key == 'name']
        if len(names) == 1:
            current_path = parent_path + (
                names[0].split(b'\0', 1)[0].decode('ascii'),)
        else:
            current_path = parent_path + (None,)
        for _ in range(child_count):
            offset = visit(offset, current_path, start + 4, child_count)
        selected = selector is None or [value for key, value in properties
                                        if key == selector[0]] == [selector[1]]
        if current_path == target and selected:
            matches.append((start, offset, parent_count_offset, parent_count))
        return offset

    visit(0, ())
    if len(matches) != 1 or matches[0][2] is None:
        raise ValueError('Target child must occur exactly once')
    start, end, count_offset, child_count = matches[0]
    changed = bytearray(data)
    struct.pack_into('<I', changed, count_offset, child_count - 1)
    del changed[start:end]
    result = bytes(changed)
    parse_apple_tree(result)
    return result


def cpu_frequencies(root):
    """Return the first CPU node's declared 32-bit clock fields, if present."""
    fields = ('timebase-frequency', 'fixed-frequency', 'clock-frequency',
              'bus-frequency', 'peripheral-frequency', 'memory-frequency')
    for node in root.walk():
        try:
            device_type = node.property('device_type')
        except KeyError:
            continue
        if device_type.split(b'\0', 1)[0] == b'cpu':
            present = {name for name, _ in node.properties}
            return {name: node.property_u32(name) for name in fields
                    if name in present}
    raise ValueError('Apple device tree has no CPU node')
