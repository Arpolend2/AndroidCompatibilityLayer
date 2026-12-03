#include "../preview_scene_segment.cpp"

#include <cstdio>
#include <vector>

int main()
{
    QPainterPath path;
    path.addRect(QRectF(0, 0, 10, 10));
    QVector<QSGGeometry::Point2D> vertices(7000);
    for (int i = 0; i < vertices.size(); ++i)
        vertices[i].set(float(i), float(i + 1));
    std::vector<SegmentNode *> segments;
    size_t total = 0;
    for (int i = 0; i < 300; ++i) {
        SegmentNode *segment = new SegmentNode;
        segment->cacheClipMesh(path, vertices.constData(), vertices.size());
        segments.push_back(segment);
        if (segment->cachedClipBytes > clipMeshSegmentLimit ||
            clipMeshBytes.load() > clipMeshGlobalLimit) {
            std::fprintf(stderr, "Clip mesh budget exceeded\n");
            return 1;
        }
        total += segment->cachedClipBytes;
    }
    if (total != clipMeshBytes.load() || total < clipMeshGlobalLimit / 2 ||
        segments.back()->cachedClipBytes != 0) {
        std::fprintf(stderr, "Global budget did not stop admission\n");
        return 1;
    }
    delete segments.front();
    segments.front() = nullptr;
    SegmentNode *replacement = new SegmentNode;
    replacement->cacheClipMesh(path, vertices.constData(), vertices.size());
    if (replacement->cachedClipBytes == 0) {
        std::fprintf(stderr, "Destroyed segment did not release its budget\n");
        return 1;
    }
    QVector<QSGGeometry::Point2D> oversized(16384);
    SegmentNode big;
    big.cacheClipMesh(path, oversized.constData(), oversized.size());
    if (!big.clipMeshes.isEmpty()) {
        std::fprintf(stderr, "Oversized entry bypassed per-segment budget\n");
        return 1;
    }
    delete replacement;
    for (SegmentNode *segment : segments)
        delete segment;
    if (clipMeshBytes.load() != 0) {
        std::fprintf(stderr, "Clip mesh budget leaked after destruction\n");
        return 1;
    }
    {
        SegmentNode limited;
        limited.cacheClipMesh(path, vertices.constData(), vertices.size());
        QPainterPath other;
        other.addRect(QRectF(1, 0, 10, 10));
        limited.cacheClipMesh(other, vertices.constData(), vertices.size());
        if (limited.clipMeshes.size() != 1 || !limited.clipMeshes.first().matches(other) ||
            limited.cachedClipBytes > clipMeshSegmentLimit) {
            std::fprintf(stderr, "Per-segment byte budget did not evict the oldest item\n");
            return 1;
        }
    }
    SegmentNode lru;
    for (int i = 0; i < 9; ++i) {
        QPainterPath candidate;
        candidate.addRect(QRectF(i, 0, 10, 10));
        lru.cacheClipMesh(candidate, vertices.constData(), 1);
    }
    if (lru.clipMeshes.size() != 8 || lru.clipMeshes.last().elements[0].x != 1) {
        std::fprintf(stderr, "Clip mesh entry limit did not evict the oldest item\n");
        return 1;
    }
    std::printf("Clip cache global and segment budgets, eviction and release passed\n");
    return 0;
}
