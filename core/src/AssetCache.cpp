#include "bfx/AssetCache.h"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <utility>

namespace bfx {
namespace {

void writeVec3(std::ostream& out, const Vec3& value)
{
    out << value.x << ' ' << value.y << ' ' << value.z;
}

bool readVec3(std::istream& in, Vec3& value)
{
    return static_cast<bool>(in >> value.x >> value.y >> value.z);
}

void writePolyhedron(std::ostream& out, const ConvexPolyhedron& polyhedron)
{
    out << "POLY " << polyhedron.vertices.size() << ' ' << polyhedron.faces.size() << '\n';
    for (const Vec3& vertex : polyhedron.vertices) {
        out << "V ";
        writeVec3(out, vertex);
        out << '\n';
    }
    for (const Face& face : polyhedron.faces) {
        out << "F " << face.vertices.size();
        for (std::size_t index : face.vertices) {
            out << ' ' << index;
        }
        out << '\n';
    }
}

bool readExpectedToken(std::istream& in, const char* expected, std::vector<std::string>& errors)
{
    std::string token;
    if (!(in >> token)) {
        errors.emplace_back(std::string("Expected token: ") + expected);
        return false;
    }
    if (token != expected) {
        errors.emplace_back(std::string("Expected token '") + expected + "', got '" + token + "'.");
        return false;
    }
    return true;
}

bool readPolyhedron(std::istream& in, ConvexPolyhedron& polyhedron, std::vector<std::string>& errors)
{
    std::size_t vertexCount = 0;
    std::size_t faceCount = 0;
    if (!readExpectedToken(in, "POLY", errors) || !(in >> vertexCount >> faceCount)) {
        errors.emplace_back("Failed to read polyhedron header.");
        return false;
    }

    polyhedron.vertices.clear();
    polyhedron.faces.clear();
    polyhedron.vertices.reserve(vertexCount);
    polyhedron.faces.reserve(faceCount);

    for (std::size_t i = 0; i < vertexCount; ++i) {
        Vec3 vertex;
        if (!readExpectedToken(in, "V", errors) || !readVec3(in, vertex)) {
            errors.emplace_back("Failed to read polyhedron vertex.");
            return false;
        }
        polyhedron.vertices.push_back(vertex);
    }

    for (std::size_t i = 0; i < faceCount; ++i) {
        std::size_t indexCount = 0;
        if (!readExpectedToken(in, "F", errors) || !(in >> indexCount)) {
            errors.emplace_back("Failed to read polyhedron face.");
            return false;
        }

        Face face;
        face.vertices.reserve(indexCount);
        for (std::size_t j = 0; j < indexCount; ++j) {
            std::size_t index = 0;
            if (!(in >> index)) {
                errors.emplace_back("Failed to read face vertex index.");
                return false;
            }
            if (index >= vertexCount) {
                errors.emplace_back("Face vertex index is out of range.");
                return false;
            }
            face.vertices.push_back(index);
        }
        polyhedron.faces.push_back(std::move(face));
    }

    return true;
}

void writeProxy(std::ostream& out, const ConvexProxy& proxy)
{
    out << "PROXY " << proxy.id << ' ' << (proxy.ghost ? 1 : 0) << ' ' << proxy.volume << ' ';
    writeVec3(out, proxy.centroid);
    out << '\n';
    writePolyhedron(out, proxy.shape);
}

bool readProxy(std::istream& in, ConvexProxy& proxy, std::vector<std::string>& errors)
{
    int ghost = 0;
    if (!readExpectedToken(in, "PROXY", errors) ||
        !(in >> proxy.id >> ghost >> proxy.volume) ||
        !readVec3(in, proxy.centroid)) {
        errors.emplace_back("Failed to read proxy header.");
        return false;
    }
    proxy.ghost = ghost != 0;
    if (!readPolyhedron(in, proxy.shape, errors)) {
        return false;
    }
    refreshDerivedData(proxy);
    proxy.sourceBounds = proxy.bounds;
    return true;
}

void writeCompound(std::ostream& out, const Compound& compound)
{
    out << "COMPOUND " << compound.id << ' ';
    writeVec3(out, compound.centroid);
    out << ' ' << compound.convexIds.size();
    for (Id id : compound.convexIds) {
        out << ' ' << id;
    }
    out << '\n';
}

bool readCompound(std::istream& in, Compound& compound, std::vector<std::string>& errors)
{
    std::size_t idCount = 0;
    if (!readExpectedToken(in, "COMPOUND", errors) ||
        !(in >> compound.id) ||
        !readVec3(in, compound.centroid) ||
        !(in >> idCount)) {
        errors.emplace_back("Failed to read compound.");
        return false;
    }

    compound.convexIds.clear();
    compound.convexIds.reserve(idCount);
    for (std::size_t i = 0; i < idCount; ++i) {
        Id id = 0;
        if (!(in >> id)) {
            errors.emplace_back("Failed to read compound convex id.");
            return false;
        }
        compound.convexIds.push_back(id);
    }

    return true;
}

} // namespace

std::string serializeAssetCache(const AssetCache& cache)
{
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << "BFXCACHE " << cache.formatVersion << '\n';

    out << "PROXIES " << cache.proxies.size() << '\n';
    for (const ConvexProxy& proxy : cache.proxies) {
        writeProxy(out, proxy);
    }

    out << "COMPOUNDS " << cache.compounds.size() << '\n';
    for (const Compound& compound : cache.compounds) {
        writeCompound(out, compound);
    }

    out << "PATTERNS " << cache.patterns.size() << '\n';
    for (const Pattern& pattern : cache.patterns) {
        out << "PATTERN " << std::quoted(pattern.name) << ' ' << pattern.cells.size() << '\n';
        for (const PatternCell& cell : pattern.cells) {
            out << "CELL " << cell.id << ' ' << cell.group << ' ' << cell.volume << '\n';
            writePolyhedron(out, cell.shape);
        }
    }

    return out.str();
}

AssetCacheParseResult deserializeAssetCache(const std::string& text)
{
    AssetCacheParseResult result;
    std::istringstream in(text);

    if (!readExpectedToken(in, "BFXCACHE", result.errors) || !(in >> result.cache.formatVersion)) {
        result.errors.emplace_back("Failed to read cache header.");
        return result;
    }
    if (result.cache.formatVersion != 1) {
        result.errors.emplace_back("Unsupported cache format version.");
        return result;
    }

    std::size_t proxyCount = 0;
    if (!readExpectedToken(in, "PROXIES", result.errors) || !(in >> proxyCount)) {
        result.errors.emplace_back("Failed to read proxy section.");
        return result;
    }
    result.cache.proxies.reserve(proxyCount);
    for (std::size_t i = 0; i < proxyCount; ++i) {
        ConvexProxy proxy;
        if (!readProxy(in, proxy, result.errors)) {
            return result;
        }
        result.cache.proxies.push_back(std::move(proxy));
    }

    std::size_t compoundCount = 0;
    if (!readExpectedToken(in, "COMPOUNDS", result.errors) || !(in >> compoundCount)) {
        result.errors.emplace_back("Failed to read compound section.");
        return result;
    }
    result.cache.compounds.reserve(compoundCount);
    for (std::size_t i = 0; i < compoundCount; ++i) {
        Compound compound;
        if (!readCompound(in, compound, result.errors)) {
            return result;
        }
        result.cache.compounds.push_back(std::move(compound));
    }

    std::size_t patternCount = 0;
    if (!readExpectedToken(in, "PATTERNS", result.errors) || !(in >> patternCount)) {
        result.errors.emplace_back("Failed to read pattern section.");
        return result;
    }
    result.cache.patterns.reserve(patternCount);
    for (std::size_t i = 0; i < patternCount; ++i) {
        Pattern pattern;
        std::size_t cellCount = 0;
        if (!readExpectedToken(in, "PATTERN", result.errors) ||
            !(in >> std::quoted(pattern.name) >> cellCount)) {
            result.errors.emplace_back("Failed to read pattern header.");
            return result;
        }

        pattern.cells.reserve(cellCount);
        for (std::size_t j = 0; j < cellCount; ++j) {
            PatternCell cell;
            if (!readExpectedToken(in, "CELL", result.errors) ||
                !(in >> cell.id >> cell.group >> cell.volume)) {
                result.errors.emplace_back("Failed to read pattern cell.");
                return result;
            }
            if (!readPolyhedron(in, cell.shape, result.errors)) {
                return result;
            }
            refreshDerivedData(cell);
            pattern.cells.push_back(std::move(cell));
        }
        result.cache.patterns.push_back(std::move(pattern));
    }

    result.ok = true;
    return result;
}

AssetCacheSummary summarizeAssetCache(const AssetCache& cache)
{
    AssetCacheSummary summary;
    summary.proxyCount = cache.proxies.size();
    summary.compoundCount = cache.compounds.size();
    summary.patternCount = cache.patterns.size();
    summary.patterns.reserve(cache.patterns.size());

    for (const ConvexProxy& proxy : cache.proxies) {
        summary.totalProxyVolume += proxy.ghost ? -proxy.volume : proxy.volume;
    }

    for (const Pattern& pattern : cache.patterns) {
        AssetPatternSummary patternSummary;
        patternSummary.name = pattern.name;
        patternSummary.cellCount = pattern.cells.size();

        std::set<Id> groups;
        bool firstCell = true;
        for (const PatternCell& cell : pattern.cells) {
            groups.insert(cell.group == 0 ? cell.id : cell.group);
            patternSummary.totalCellVolume += cell.volume;
            if (firstCell) {
                patternSummary.minCellVolume = cell.volume;
                patternSummary.maxCellVolume = cell.volume;
                firstCell = false;
            } else {
                patternSummary.minCellVolume = std::min(patternSummary.minCellVolume, cell.volume);
                patternSummary.maxCellVolume = std::max(patternSummary.maxCellVolume, cell.volume);
            }
        }

        patternSummary.groupCount = groups.size();
        summary.patterns.push_back(std::move(patternSummary));
    }

    return summary;
}

} // namespace bfx
