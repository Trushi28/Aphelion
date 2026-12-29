#pragma once
#include "frameworks.hpp"

namespace mach::oc {

Kind* const g_kinds[] = {
#include "kinds.inc"
};
const u32 KINDS = sizeof(g_kinds) / sizeof(g_kinds[0]);

/// Names whose text is not the name itself.
struct NamedText {
    const char* name;
    const char* text;
};
inline constexpr NamedText NAMED_TEXTS[] = {
    { "NSLocalizedDescriptionKey", "NSLocalizedDescription" },
    { "NSLocalizedFailureReasonErrorKey", "NSLocalizedFailureReason" },
    { "NSLocalizedRecoverySuggestionErrorKey", "NSLocalizedRecoverySuggestion" },
    { "NSUnderlyingErrorKey", "NSUnderlyingError" },
    { "NSFilePathErrorKey", "NSFilePath" },
    { "NSURLErrorKey", "NSURL" },
    { "NSDefaultRunLoopMode", "kCFRunLoopDefaultMode" },
    { "NSRunLoopCommonModes", "kCFRunLoopCommonModes" },
    { "NSFontAttributeName", "NSFont" },
    { "NSParagraphStyleAttributeName", "NSParagraphStyle" },
    { "NSForegroundColorAttributeName", "NSColor" },
    { "NSBackgroundColorAttributeName", "NSBackgroundColor" },
    { "NSUnderlineStyleAttributeName", "NSUnderline" },
    { "NSStrikethroughStyleAttributeName", "NSStrikethrough" },
    { "NSStrokeColorAttributeName", "NSStrokeColor" },
    { "NSStrokeWidthAttributeName", "NSStrokeWidth" },
    { "NSKernAttributeName", "NSKern" },
    { "NSLinkAttributeName", "NSLink" },
    { "NSShadowAttributeName", "NSShadow" },
    { "NSBaselineOffsetAttributeName", "NSBaselineOffset" },
    { "NSAttachmentAttributeName", "NSAttachment" },
    { "NSToolTipAttributeName", "NSToolTip" },
    { "NSCursorAttributeName", "NSCursor" },
    { "NSPasteboardTypeString", "public.utf8-plain-text" },
    { "NSPasteboardTypeURL", "public.url" },
    { "NSPasteboardTypeFileURL", "public.file-url" },
    { "NSPasteboardTypePNG", "public.png" },
    { "NSPasteboardTypeTIFF", "public.tiff" },
    { "NSPasteboardTypeRTF", "public.rtf" },
    { "NSPasteboardTypeHTML", "public.html" },
    { "NSStringPboardType", "NSStringPboardType" },
    { "NSCalendarIdentifierGregorian", "gregorian" },
};

struct Constant {
    char* name;
    const void* value;
    Str text;
    Constant* next;
};
inline constinit Constant* g_constants = nullptr;

/// Text constants of the frameworks are made when somebody first asks: nearly all of them say their own name.
inline const void* text_constant(const char* name) {
    static constinit Lock lock{};
    Guard guard(lock);
    for (Constant* c = g_constants; c; c = c->next)
        if (strcmp(c->name, name) == 0) return &c->value;
    Constant* c = static_cast<Constant*>(calloc(1, sizeof(Constant)));
    if (!c) return nullptr;
    c->name = strdup(name);
    const char* says = c->name;
    for (const NamedText& t : NAMED_TEXTS)
        if (strcmp(t.name, name) == 0) says = t.text;
    c->text.isa = &ConstantString.plain;
    c->text.flags = NARROW;
    c->text.data = const_cast<char*>(says);
    c->text.count = strlen(says);
    c->value = &c->text;
    c->next = g_constants;
    g_constants = c;
    return &c->value;
}
/// Asked only for names that are read and never called, so what is no class is a text.
inline bool is_text_constant(const char* name) {
    for (const char* first : { "NS", "kC", "kUT", "kSec", "kIO", "kAX", "kLS" })
        if (strncmp(name, first, strlen(first)) == 0) return true;
    return false;
}

inline const void* class_symbol(const char* name) {
    const bool plain = strncmp(name, "_OBJC_CLASS_$_", 14) == 0, meta = strncmp(name, "_OBJC_METACLASS_$_", 18) == 0;
    if (!plain && !meta) return nullptr;
    Kind* k = kind_named(name + (plain ? 14 : 18));
    return !k ? nullptr : plain ? &k->plain : &k->meta;
}
inline const void* framework_name(const char* name) {
    if (*name != '_') return nullptr;
    if (is_text_constant(name + 1)) return text_constant(name + 1);
    const bool plain = strncmp(name, "_OBJC_CLASS_$_", 14) == 0, meta = strncmp(name, "_OBJC_METACLASS_$_", 18) == 0;
    if (plain || meta) {
        const Class c = stand_in(name + (plain ? 14 : 18));
        return plain ? c : c->isa;
    }
    return nullptr;
}

inline void take_module(const dyld::Module& m) {
    ImageParts p{};
    p.image = &m;
    for (u32 i = 0; i < m.image.specials; ++i) {
        const macho::Special& s = m.image.special[i];
        const u64 at = s.address + m.slide, n = s.bytes / 8;
        switch (s.kind) {
            case macho::Section::Classes:
                p.classes = reinterpret_cast<Class*>(at);
                p.class_count = n;
                break;
            case macho::Section::Categories:
                p.categories = reinterpret_cast<Category**>(at);
                p.category_count = n;
                break;
            case macho::Section::Selectors:
                p.names = reinterpret_cast<SEL*>(at);
                p.name_count = n;
                break;
            case macho::Section::Protocols:
                p.protocols = reinterpret_cast<Protocol**>(at);
                p.protocol_count = n;
                break;
            default: break;
        }
    }
    if (p.classes || p.categories || p.names || p.protocols) take_image(p);
}
inline void load_module(const dyld::Module& m) { run_loads(&m); }

inline void start_frameworks() {
    dyld::g_framework_name = &framework_name;
    dyld::g_take_module = &take_module;
    dyld::g_load_module = &load_module;
    g_end_pool = &end_thread;
    add_list_files();
    add_text_drawing();
    g_fetch_letters = &desk::look;
    g_forgive = &forgives;
}

}
