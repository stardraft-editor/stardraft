"""Writes .NET BinaryFormatter streams (MS-NRBF), the format of EUD Editor 3's project files (.e3s).

Used by the test corpus (tools/tests/ee3_corpus.py) to make EUD Editor 3 projects that stress the importer. Only the
record kinds that EUD Editor 3's files use are written: the header, BinaryLibrary, ClassWithMembersAndTypes,
SystemClassWithMembersAndTypes (System.Version), BinaryObjectString, ObjectNull, the single-dimension arrays, and
MessageEnd. No object is shared, so there are no references and no cycles.

Values:
  None            null
  str             String (UTF-8, length-prefixed)
  bool            Boolean
  int             Int32 (Int64, UInt32, Byte: the wrappers below)
  float           Double
  Obj             a class record: Obj(type_name, members, library); members: a list of (name, value) pairs
  Enum            an enum: Enum(type_name, value) (a class with value__)
  List            a List`1: List(element_type_name, items) (System.Collections.Generic.List`1, library mscorlib)
  Arr             an array: Arr(kind, items); kind "string", "object", or a primitive ("byte", "bool", "uint32")
  Ver             System.Version: Ver(major, minor, build, revision)

The output is deterministic: the same value gives the same bytes.
"""
import struct

LIB_EUD = "EUD Editor 3, Version=0.19.6.0, Culture=neutral, PublicKeyToken=null"
LIB_MSCORLIB = "mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089"

# RecordTypeEnumeration (MS-NRBF 2.1.2.1)
SERIALIZED_HEADER, SYSTEM_CLASS_WITH_MEMBERS_AND_TYPES, CLASS_WITH_MEMBERS_AND_TYPES = 0, 4, 5
BINARY_OBJECT_STRING, OBJECT_NULL, MESSAGE_END, BINARY_LIBRARY = 6, 10, 11, 12
ARRAY_SINGLE_PRIMITIVE, ARRAY_SINGLE_OBJECT, ARRAY_SINGLE_STRING = 15, 16, 17
# BinaryTypeEnumeration (MS-NRBF 2.1.2.3)
T_PRIMITIVE, T_STRING, T_OBJECT, T_SYSTEM_CLASS, T_CLASS, T_OBJECT_ARRAY, T_STRING_ARRAY, T_PRIMITIVE_ARRAY = range(8)
# PrimitiveTypeEnumeration (MS-NRBF 2.1.2.2)
P_BOOLEAN, P_BYTE, P_DOUBLE, P_INT32, P_INT64, P_UINT32, P_DATETIME = 1, 2, 6, 8, 9, 15, 13
PRIM = {"bool": P_BOOLEAN, "byte": P_BYTE, "int32": P_INT32, "int64": P_INT64, "uint32": P_UINT32, "double": P_DOUBLE,
        "datetime": P_DATETIME}


class Int64(int):
    pass


class UInt32(int):
    pass


class Byte(int):
    pass


class DateTime(int):
    """A DateTime: its ticks (the low 62 bits; the kind is in the top 2)."""
    pass


class Obj:
    def __init__(self, type_name, members, library=LIB_EUD):
        self.type_name = type_name
        self.members = list(members.items()) if isinstance(members, dict) else list(members)
        self.library = library


class Enum:
    def __init__(self, type_name, value, library=LIB_EUD):
        self.type_name, self.value, self.library = type_name, int(value), library


class List:
    def __init__(self, element_type_name, items):
        self.element_type_name, self.items = element_type_name, list(items)


class Arr:
    def __init__(self, kind, items):
        self.kind, self.items = kind, list(items)


class Ver:
    def __init__(self, major, minor, build, revision):
        self.parts = (major, minor, build, revision)


def _len7(n):
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def _lpstr(s):
    raw = s.encode("utf-8")
    return _len7(len(raw)) + raw


def _prim_kind(v):
    if isinstance(v, bool):
        return "bool"
    if isinstance(v, Int64):
        return "int64"
    if isinstance(v, UInt32):
        return "uint32"
    if isinstance(v, Byte):
        return "byte"
    if isinstance(v, DateTime):
        return "datetime"
    if isinstance(v, int):
        return "int32"
    if isinstance(v, float):
        return "double"
    raise ValueError("not a primitive: %r" % (v,))


def _prim_bytes(code, v):
    if code == P_BOOLEAN:
        return bytes([1 if v else 0])
    if code == P_BYTE:
        return bytes([int(v) & 0xFF])
    if code == P_INT32:
        return struct.pack("<i", int(v))
    if code == P_INT64:
        return struct.pack("<q", int(v))
    if code == P_UINT32:
        return struct.pack("<I", int(v))
    if code == P_DOUBLE:
        return struct.pack("<d", float(v))
    if code == P_DATETIME:
        return struct.pack("<Q", int(v))
    raise ValueError("primitive code %d" % code)


class _Writer:
    def __init__(self):
        self.out = bytearray()
        self.next_id = 1
        self.libs = {}
        self.next_lib = 1

    def _id(self):
        i = self.next_id
        self.next_id += 1
        return i

    def _library(self, name):
        """The id of a library; its BinaryLibrary record is written the first time it is used."""
        if name not in self.libs:
            self.next_lib += 1
            self.libs[name] = self.next_lib
            self.out += bytes([BINARY_LIBRARY]) + struct.pack("<i", self.next_lib) + _lpstr(name)
        return self.libs[name]

    def _type_info(self, v):
        """(BinaryTypeEnum, additional info) of a member value, written before the values of the class."""
        if v is None or isinstance(v, str):
            return T_STRING, b""
        if isinstance(v, (bool, int, float)):
            return T_PRIMITIVE, bytes([_prim_code(v)])
        if isinstance(v, Ver):
            return T_SYSTEM_CLASS, _lpstr("System.Version")
        if isinstance(v, Obj):
            return T_CLASS, _lpstr(v.type_name) + struct.pack("<i", self._library(v.library))
        if isinstance(v, Enum):
            return T_CLASS, _lpstr(v.type_name) + struct.pack("<i", self._library(v.library))
        if isinstance(v, List):
            return T_CLASS, _lpstr(_list_name(v)) + struct.pack("<i", self._library(LIB_MSCORLIB))
        if isinstance(v, Arr):
            if v.kind == "string":
                return T_STRING_ARRAY, b""
            if v.kind == "object":
                return T_OBJECT_ARRAY, b""
            return T_PRIMITIVE_ARRAY, bytes([PRIM[v.kind]])
        raise ValueError("unsupported value %r" % (v,))

    def obj(self, o):
        """A class record (Obj, Enum, List). Returns its object id."""
        if isinstance(o, Enum):
            return self._class(o.type_name, [("value__", o.value)], o.library)
        if isinstance(o, Obj):
            return self._class(o.type_name, o.members, o.library)
        if isinstance(o, List):
            items = Arr("object", o.items)
            members = [("_items", items), ("_size", len(o.items)), ("_version", 0)]
            return self._class(_list_name(o), members, LIB_MSCORLIB)
        raise ValueError("not a class: %r" % (o,))

    def _class(self, type_name, members, library):
        infos = [self._type_info(v) for _, v in members]  # may write BinaryLibrary records, before this record
        lib = self._library(library)
        oid = self._id()
        head = bytes([CLASS_WITH_MEMBERS_AND_TYPES]) + struct.pack("<i", oid) + _lpstr(type_name)
        head += struct.pack("<i", len(members))
        for name, _ in members:
            head += _lpstr(name)
        head += bytes(code for code, _ in infos)
        head += b"".join(add for _, add in infos)
        head += struct.pack("<i", lib)
        self.out += head
        for _, v in members:
            self._value(v)
        return oid

    def _value(self, v):
        if v is None:
            self.out.append(OBJECT_NULL)
        elif isinstance(v, str):
            self._string(v)
        elif isinstance(v, (bool, int, float)):
            self.out += _prim_bytes(_prim_code(v), v)
        elif isinstance(v, Ver):
            self._version(v)
        elif isinstance(v, Arr):
            self._array(v)
        elif isinstance(v, (Obj, Enum, List)):
            self.obj(v)
        else:
            raise ValueError("unsupported value %r" % (v,))

    def _string(self, s):
        self.out += bytes([BINARY_OBJECT_STRING]) + struct.pack("<i", self._id()) + _lpstr(s)

    def _version(self, v):
        oid = self._id()
        self.out += bytes([SYSTEM_CLASS_WITH_MEMBERS_AND_TYPES]) + struct.pack("<i", oid) + _lpstr("System.Version")
        names = ["_Major", "_Minor", "_Build", "_Revision"]
        self.out += struct.pack("<i", len(names)) + b"".join(_lpstr(n) for n in names)
        self.out += bytes([T_PRIMITIVE] * 4) + bytes([P_INT32] * 4)
        for p in v.parts:
            self.out += struct.pack("<i", int(p))

    def _array(self, a):
        if a is None:
            self.out.append(OBJECT_NULL)
            return
        if a.kind == "string":
            self.out += bytes([ARRAY_SINGLE_STRING]) + struct.pack("<i", self._id()) + struct.pack("<i", len(a.items))
            for s in a.items:
                if s is None:
                    self.out.append(OBJECT_NULL)
                elif isinstance(s, str):
                    self._string(s)
        elif a.kind == "object":
            self.out += bytes([ARRAY_SINGLE_OBJECT]) + struct.pack("<i", self._id()) + struct.pack("<i", len(a.items))
            for o in a.items:
                self._value(o)
        else:
            code = PRIM[a.kind]
            self.out += bytes([ARRAY_SINGLE_PRIMITIVE]) + struct.pack("<i", self._id()) + struct.pack("<i", len(a.items))
            self.out.append(code)
            for x in a.items:
                self.out += _prim_bytes(code, x)


def _prim_code(v):
    return PRIM[_prim_kind(v)]


def _list_name(lst):
    return "System.Collections.Generic.List`1[[%s, %s]]" % (lst.element_type_name, LIB_EUD)


def dumps(root):
    """The bytes of a BinaryFormatter stream whose root is an Obj (the file a .e3s is)."""
    w = _Writer()
    root_id = w.next_id
    w.obj(root)
    head = bytes([SERIALIZED_HEADER]) + struct.pack("<i", root_id) + struct.pack("<i", -1)
    head += struct.pack("<ii", 1, 0)
    return head + bytes(w.out) + bytes([MESSAGE_END])
