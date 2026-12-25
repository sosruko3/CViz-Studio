#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cviz {

enum class LangStandard {
    Auto,
    C11,
    C17,
    Cpp17,
    Cpp20,
};

enum class LayoutMode {
    Auto,
    Binary,
    Nary,
    Heap,
    Graph,
    Array,
    Stack,
    Queue,
    HashTable,
    Grid2D,
    MultiArray,
};

enum class CanvasScrollMode {
    Auto = 0,
    MouseZoom = 1,
    TrackpadPan = 2,
};

struct ColorRule {
    std::string field;
    std::string op = "=="; // "==", "!=", ">", "<", ">=", "<=", "contains"
    std::string value;
    std::string colorHex;
};

struct IndexLinkRule {
    std::string sourceArray;
    std::string sourceField; // optional for struct arrays (e.g. "index")
    std::string targetArray;
    std::string colorHex = "#38bdf8";
};

struct IslandSettings {
    LayoutMode layoutMode = LayoutMode::Auto;
    LangStandard langStd = LangStandard::Auto;
    std::string primaryField = "auto";
    std::vector<std::string> hiddenEdges;
    std::vector<std::string> shownVars;
    std::map<std::string, LayoutMode> varLayoutOverrides;
    std::vector<ColorRule> colorRules{
        {"color", "==", "R", "#ef4444"},
        {"color", "==", "B", "#334155"},
    };
    std::vector<IndexLinkRule> indexLinkRules;
};

struct AppSettings {
    // Active island structural settings (synced with selected IslandSettings)
    LayoutMode layoutMode = LayoutMode::Auto;
    std::string primaryField = "auto";
    std::vector<std::string> hiddenEdges;
    std::vector<std::string> shownVars;
    std::map<std::string, LayoutMode> varLayoutOverrides;
    std::vector<ColorRule> colorRules{
        {"color", "==", "R", "#ef4444"},
        {"color", "==", "B", "#334155"},
    };
    std::vector<IndexLinkRule> indexLinkRules;

    // Global visual & tracer settings
    std::string themeId = "studio_dark";
    bool showNulls = true;
    bool showLevels = true;
    bool showAddresses = false;
    bool showPointerTags = true;
    bool showAllFields = true;
    int maxSteps = 400;
    int maxNodes = 80;
    double playbackSpeed = 1.0;
    double inputSensitivity = 1.0;
    CanvasScrollMode scrollMode = CanvasScrollMode::Auto;
    bool showCostPills = true;
    bool showVarAddresses = false;

    IslandSettings toIslandSettings(LangStandard std = LangStandard::Auto) const {
        return {layoutMode, std, primaryField, hiddenEdges, shownVars, varLayoutOverrides, colorRules, indexLinkRules};
    }

    void applyIslandSettings(const IslandSettings& is) {
        layoutMode = is.layoutMode;
        primaryField = is.primaryField;
        hiddenEdges = is.hiddenEdges;
        shownVars = is.shownVars;
        varLayoutOverrides = is.varLayoutOverrides;
        colorRules = is.colorRules;
        indexLinkRules = is.indexLinkRules;
    }
};

struct CompileDiagnostic {
    std::string file;
    int line = 1;
    int col = 1;
    std::string message;
};

struct CompileError {
    std::string raw;
    std::vector<CompileDiagnostic> errors;
};

struct StackFrame {
    std::string func;
    std::string file;
    int line = 0;
    std::string rsp;
    std::string rbp;
    std::map<std::string, std::string> args;
    std::map<std::string, std::string> locals;
    std::map<std::string, std::string> argAddrs;
    std::map<std::string, std::string> localAddrs;
};

using RegisterMap = std::map<std::string, std::string>;

struct StructFieldLayout {
    std::string name;
    std::string typeName;
    int byteOffset = 0;
    int byteSize = 0;
    int alignment = 1;
};

struct StructLayoutInfo {
    std::string name;
    int totalSize = 0;
    int alignment = 1;
    std::vector<StructFieldLayout> fields;
};

struct HeapAlloc {
    std::string addr;
    int size = 0;
    std::string file;
    int line = 0;
    int allocStep = 0;
};

struct MemoryStats {
    int liveBytes = 0;
    int liveCount = 0;
    int peakBytes = 0;
    int totalAllocs = 0;
    int totalFrees = 0;
    std::vector<HeapAlloc> activeLeaks;
};

struct AsmInstruction {
    std::string addrHex; // canonical lowercase "0x401120"
    std::string text;    // Intel syntax instruction text
    std::string file;
    int line = 0;
};

struct AsmFunction {
    std::string name;
    std::vector<AsmInstruction> instructions;
};

struct AsmUnit {
    std::string optLevel = "-O0";
    std::string arch; // canonical: "x86_64" | "arm64" | ""
    bool available = false;
    std::string error;
    std::vector<AsmFunction> functions;
};

struct ArraySlice {
    std::string name;
    std::string scope;
    std::vector<std::string> values;
};

struct GridSlice {
    std::string name;
    std::string scope;
    int rows = 0;
    int cols = 0;
    std::vector<std::vector<std::string>> values;
};

struct StructArrayElement {
    std::vector<std::pair<std::string, std::string>> fields;

    std::optional<std::string> findField(const std::string& key) const {
        for (const auto& [k, v] : fields) {
            if (k == key) return v;
        }
        return std::nullopt;
    }
};

struct StructArraySlice {
    std::string name;
    std::string scope;
    std::string elementType;
    std::vector<StructArrayElement> elements;
};

struct GraphNode {
    std::string addr;
    std::string type;
    std::vector<std::pair<std::string, std::string>> fields; // ordered field list
    std::vector<std::string> nullEdges;

    std::optional<std::string> findField(const std::string& key) const {
        for (const auto& [k, v] : fields) {
            if (k == key) return v;
        }
        return std::nullopt;
    }
};

struct GraphEdge {
    std::string from;
    std::string to;
    std::string label;
};

struct GraphData {
    std::vector<std::string> roots;
    std::map<std::string, GraphNode> nodes;
    std::vector<GraphEdge> edges;
};

struct TraceStep {
    int step = 0;
    int line = 0;
    std::string file;
    std::string func;
    std::string event = "step"; // "step" | "exit" | "sigsegv" | "max_steps"
    std::string errorMsg;
    std::string stdoutText;
    std::vector<StackFrame> stack;
    std::map<std::string, std::vector<std::string>> pointers;
    std::vector<ArraySlice> arrays;
    std::vector<GridSlice> grids;
    std::vector<StructArraySlice> structArrays;
    GraphData graph;
    RegisterMap registers;
    MemoryStats memory;
};

struct TraceResult {
    std::string filePath;     // file or project directory path
    std::string displayFile;
    std::vector<std::string> projectFiles; // all source files when multi-file project
    std::vector<std::string> sourceLines;
    std::optional<CompileError> compileError;
    bool truncated = false;
    bool cancelled = false;
    std::vector<TraceStep> steps;
    std::map<std::string, StructLayoutInfo> structLayouts;
    AsmUnit asmO0;
    std::string arch; // canonical: "x86_64" | "arm64" | ""
    std::string abi;  // canonical: "sysv" | "win64" | "aapcs64" | ""
    std::string sourceHash;
};

} // namespace cviz
