#!/usr/bin/env python3
"""Write the traced version of every Vulkan function the renderer calls.

    make_traced_calls.py VK_XML RENDERER_SOURCE_FOLDER OUTPUT_FILE

VK_XML                    Vulkan's own registry (vk.xml, beside the Vulkan headers): every function's parameters and
                          every structure's members, with the lengths of the arrays they point at
RENDERER_SOURCE_FOLDER    ngl_vk/src: ngl_vk_functions.h lists the functions, and the structures its sources name are
                          the ones written out when they hang on a pNext

For each function the output has a function of the same parameters that writes the call into the CallTrace
(call_trace.h), calls the real one, and gives every handle it returned a number. Structures are written member by
member, and what their pointers point at too. Included by tracing_loader.cpp.
"""
import pathlib
import re
import sys
import xml.etree.ElementTree as ElementTree

LISTED_FUNCTION = re.compile(r"\bF\((vk\w+)\)")
STRUCTURE_NAME = re.compile(r"\bVk[A-Z]\w+\b")
REAL_NUMBERS = {"float", "double"}
SIGNED_NUMBERS = {"int32_t", "int64_t", "int"}


class Variable:
    """A function's parameter or a structure's member."""

    def __init__(self, element):
        self.name = element.findtext("name")
        self.type = element.findtext("type")
        before_name = (element.text or "") + (element.find("type").tail or "")
        after_name = element.find("name").tail or ""
        self.declaration = " ".join("".join(piece for piece in element.itertext()).split())
        comment = element.findtext("comment")
        if comment:
            self.declaration = self.declaration.replace(" ".join(comment.split()), "").strip()
        self.stars = before_name.count("*")
        self.is_const = "const" in before_name
        constant = element.find("enum")
        length = re.search(r"\[(\w*)\]", after_name + (constant.text + "]" if constant is not None else ""))
        self.fixed_length = (length.group(1) or constant.text) if length else None
        # altlen: the length as a C expression, where len is a formula for the specification's text
        self.lengths = (element.get("altlen") or element.get("len") or "").split(",")


class Registry:
    def __init__(self, path):
        root = ElementTree.parse(path).getroot()
        self.structures, self.unions, self.handles, self.extending, self.type_value_of = {}, set(), set(), {}, {}
        for entry in root.findall("types/type"):
            name, category = entry.get("name") or entry.findtext("name"), entry.get("category")
            if category == "handle" and not entry.get("alias"):
                self.handles.add(name)
            elif category == "union":
                self.unions.add(name)
            elif category == "struct" and not entry.get("alias"):
                members = [member for member in entry.findall("member") if "vulkan" in member.get("api", "vulkan").split(",")]
                self.structures[name] = [Variable(member) for member in members]
                if entry.get("structextends") and members[0].get("values"):
                    self.type_value_of[name] = members[0].get("values")
        self.functions = {}
        for command in root.findall("commands/command"):
            if command.find("proto") is None or "vulkan" not in command.get("api", "vulkan").split(","):
                continue
            parameters = [parameter for parameter in command.findall("param")
                          if "vulkan" in parameter.get("api", "vulkan").split(",")]
            self.functions[command.findtext("proto/name")] = (command.findtext("proto/type"),
                                                              [Variable(parameter) for parameter in parameters])


class Writer:
    """Writes the statements that put one variable into the trace."""

    def __init__(self, registry):
        self.registry = registry
        self.wanted_structures = []         # in the order they were met

    def _length(self, variable, siblings, prefix):
        """The number of things a pointer points at, as C; None for one thing."""
        length = variable.lengths[0]
        if not length or length == "null-terminated":
            return None
        if "->" in length:                  # pAllocateInfo->descriptorSetCount
            return length
        named = {sibling.name: sibling for sibling in siblings}

        def with_prefix(found):
            word = found.group(0)
            return ("*" if word in named and named[word].stars else "") + prefix + word if word in named else word
        return re.sub(r"[A-Za-z_]\w*", with_prefix, length)

    def _one(self, variable, name, value):
        """One value (not a pointer) of the variable's type."""
        if variable.type in self.registry.handles:
            return f'trace.handle({name}, "{variable.type}", (uint64_t){value});'
        if variable.type in self.registry.unions:
            return f"trace.bytes({name}, &{value}, sizeof {value});"
        if variable.type in self.registry.structures:
            if variable.type not in self.wanted_structures:
                self.wanted_structures.append(variable.type)
            return f"trace.open({name}); write_members({value}); trace.close();"
        if variable.type in REAL_NUMBERS:
            return f"trace.real({name}, {value});"
        if variable.type.startswith("PFN_"):
            return f"trace.number({name}, {value} != nullptr);"
        cast = "(long long)" if variable.type in SIGNED_NUMBERS else "(unsigned long long)"
        return f"trace.number({name}, {cast}{value});"

    def statements(self, variable, siblings, prefix):
        """What the caller gives with this variable. Things a function only writes to are not written down."""
        name, value = f'"{variable.name}"', prefix + variable.name
        if variable.name == "pNext":
            return [f"write_next({value});"]
        if variable.name == "sType":
            return []
        if variable.type == "VkAllocationCallbacks":
            return [f"trace.number({name}, {value} != nullptr);"]
        if variable.fixed_length:
            if variable.type == "char":
                return [f"trace.text({name}, {value});"]
            return [f"for (uint32_t i = 0; i < {variable.fixed_length}; i++) {{ {self._one(variable, name, value + '[i]')} }}"]
        if not variable.stars:
            return [self._one(variable, name, value)]
        if not variable.is_const:
            return [f"trace.number({name}, {value} != nullptr);     // written by the function"]
        length = self._length(variable, siblings, prefix)
        if variable.type == "char":
            if variable.stars == 1:
                return [f"trace.text({name}, {value});"]
            return [f"for (uint32_t i = 0; i < {length}; i++) trace.text({name}, {value}[i]);"]
        if variable.type == "void":
            if length is None:
                return [f"trace.number({name}, {value} != nullptr);"]
            return [f"trace.bytes({name}, {value}, (size_t)({length}));"]
        if variable.type == "uint32_t" and variable.name == "pCode":
            return [f"trace.bytes({name}, {value}, (size_t){prefix}codeSize);"]
        if length is None:
            return [f"if ({value}) {{ {self._one(variable, name, '(*' + value + ')')} }} else trace.none({name});"]
        return [f"if (!{value}) trace.none({name});",
                f"else for (uint32_t i = 0; i < (uint32_t)({length}); i++) {{ {self._one(variable, name, value + '[i]')} }}"]


# Structures whose members say too little by themselves about what the GPU uses: tracing_loader.cpp writes them. With each: the structures
# whose writers it uses.
WRITTEN_BY_HAND = {"VkWriteDescriptorSet": ["VkDescriptorBufferInfo", "VkDescriptorImageInfo"],
                   "VkRenderPassBeginInfo": ["VkRect2D"]}


def structure_writer(registry, writer, name):
    if name in WRITTEN_BY_HAND:
        writer.wanted_structures += [needed for needed in WRITTEN_BY_HAND[name] if needed not in writer.wanted_structures]
        return ""
    members = registry.structures[name]
    lines = [statement for member in members for statement in writer.statements(member, members, "from.")]
    return f"\nvoid write_members(const {name} &from)\n{{\n" + "".join(f"    {line}\n" for line in lines) + "}\n"


def traced_function(registry, writer, name):
    result, parameters = registry.functions[name]
    declaration = ", ".join(parameter.declaration for parameter in parameters)
    arguments = ", ".join(parameter.name for parameter in parameters)
    lines = []
    if name.startswith(DESTROYERS) and parameters[-2].type in registry.handles:
        lines.append(f"if (!{parameters[-2].name}) return;")
    lines.append(f'trace.begin_call("{name}");')
    for parameter in parameters:
        lines += writer.statements(parameter, parameters, "")
    lines.append(f"before_{name}({arguments});" if name in HAND_WRITTEN_BEFORE else "")
    call = f"{REAL_CALL_MADE_BY[name]}(real_{name}, {arguments})" if name in REAL_CALL_MADE_BY else f"real_{name}({arguments})"
    if result == "VkResult" and name.startswith(MAKERS):
        call = f"refuses() ? VK_ERROR_OUT_OF_DEVICE_MEMORY : {call}"
    lines.append(("" if result == "void" else f"const {result} result = ") + call + ";")
    if result != "void":
        lines.append("trace.number(\"result\", (long long)result);")
    for parameter in parameters:
        if parameter.type in registry.handles and parameter.stars and not parameter.is_const:
            length = writer._length(parameter, parameters, "") or "1"
            lines.append(f"if ({parameter.name}{'' if result == 'void' else ' && result >= 0'}) "
                         f"for (uint32_t i = 0; i < (uint32_t)({length}); i++) "
                         f'trace.new_handle("{parameter.type}", (uint64_t){parameter.name}[i]);')
    lines.append(f"if (result == VK_SUCCESS) after_{name}({arguments});" if name in HAND_WRITTEN_AFTER else "")
    lines.append("trace.end_call();")
    lines.append(f"end_{name}();" if name in HAND_WRITTEN_END else "")
    if result != "void":
        lines.append("return result;")
    body = "".join(f"    {line}\n" for line in lines if line)
    return (f"\nPFN_{name} real_{name};\nVKAPI_ATTR {result} VKAPI_CALL traced_{name}({declaration})\n"
            f"{{\n{body}}}\n")


# Functions tracing_loader.cpp does something more for: before the real call, after a call that worked, and once the
# call has been written down; and those whose real call it makes itself, because nothing may be drawn or because the
# window is a made-up one.
HAND_WRITTEN_BEFORE = {"vkFreeMemory", "vkUnmapMemory"}
HAND_WRITTEN_AFTER = {"vkCreateInstance", "vkCreateDevice", "vkAllocateMemory", "vkMapMemory", "vkCreateBuffer",
                      "vkBindBufferMemory", "vkCreateRenderPass"}
HAND_WRITTEN_END = {"vkQueueSubmit"}
MAKERS = ("vkCreate", "vkAllocate", "vkMapMemory")      # the calls a driver without memory left refuses
DESTROYERS = ("vkDestroy", "vkFreeMemory")              # does nothing when handed no object: such a call is left out
REAL_CALL_MADE_BY = {"vkQueueSubmit": "submit", "vkWaitForFences": "wait_for_fences",
                     "vkCreateGraphicsPipelines": "make_pipelines",
                     "vkCmdBindPipeline": "bind_pipeline", "vkDestroyPipeline": "destroy_pipeline",
                     "vkGetPhysicalDeviceSurfaceSupportKHR": "made_up_window.support",
                     "vkGetPhysicalDeviceSurfaceCapabilitiesKHR": "made_up_window.capabilities",
                     "vkGetPhysicalDeviceSurfaceFormatsKHR": "made_up_window.formats",
                     "vkGetPhysicalDeviceSurfacePresentModesKHR": "made_up_window.present_modes",
                     "vkAcquireNextImageKHR": "made_up_window.acquire", "vkQueuePresentKHR": "made_up_window.present"}


def main():
    vk_xml, source_folder, output = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    registry = Registry(vk_xml)
    names = LISTED_FUNCTION.findall((source_folder / "ngl_vk_functions.h").read_text())
    names = [name for name in dict.fromkeys(names) if name != "vkGetDeviceProcAddr"]
    writer = Writer(registry)
    functions = [traced_function(registry, writer, name) for name in names]

    named_in_sources = set()
    for path in source_folder.rglob("*"):
        if path.suffix in (".h", ".cpp", ".inc") and path.is_file():
            named_in_sources |= set(STRUCTURE_NAME.findall(path.read_text(errors="replace")))
    chained = sorted(name for name in registry.type_value_of if name in named_in_sources)
    for name in chained:
        if name not in writer.wanted_structures:
            writer.wanted_structures.append(name)
    structures = []
    for name in writer.wanted_structures:           # (grows while its members are written)
        structures.append(structure_writer(registry, writer, name))

    cases = "".join(f"        case {registry.type_value_of[name]}:\n"
                    f'            trace.open("{name}"); write_members(*(const {name} *)next); trace.close();\n            return;\n'
                    for name in chained)
    text = [f"// Written by make_traced_calls.py: {len(names)} functions, {len(structures)} structures.\n",
            "void write_next(const void *next);\n",
            "".join(f"void write_members(const {name} &from);\n" for name in writer.wanted_structures)]
    text += structures
    text.append("\n// A structure hanging on another's pNext (which goes on with its own).\n"
                "void write_next(const void *next)\n{\n    if (!next)\n        return;\n"
                "    switch (((const VkBaseInStructure *)next)->sType) {\n" + cases +
                '        default:\n            trace.number("pNext of a type that is not written out", '
                "((const VkBaseInStructure *)next)->sType);\n            write_next(((const VkBaseInStructure *)next)->pNext);\n    }\n}\n")
    text += functions
    text.append("\nconst TracedFunction TRACED_FUNCTIONS[] = {\n" +
                "".join(f'    {{ "{name}", (PFN_vkVoidFunction)&traced_{name}, (PFN_vkVoidFunction *)&real_{name} }},\n' for name in names) +
                "};\n")
    output.write_text("".join(text))


if __name__ == "__main__":
    main()
