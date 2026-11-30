#pragma once
#include "gfx.h"
#include "job_pool.h"
#include "online_icons.h"
#include <memory>
#include <string>
#include <vector>

/// The editor's online-library results: loads the index once, runs searches and
/// downloads thumbnails a few at a time on the job pool. UI thread only.
class LibrarySearch {
public:
    struct Tile {
        LibraryIcon icon;
        Texture tex;
        bool loading = true;
        bool queued = false;
        bool failed = false;
        bool duplicate = false; // same picture as an earlier tile (themes often alias one file)
        uint64_t hash = 0;
    };

    explicit LibrarySearch(JobPool& jobs) : m_jobs(jobs) {}

    /// Start loading the index unless it is loaded or loading already.
    void EnsureIndex();
    bool IndexLoading() const { return m_indexLoading; }
    bool HasIndex() const { return m_index != nullptr; }
    const std::string& IndexError() const { return m_indexError; }

    /// Show matches for these queries (first = what the user typed). Does nothing if
    /// they are the ones already shown; remembered and run later if the index isn't loaded yet.
    /// style >= 0 (an IconLibrary) keeps to that library; with an empty search text it then
    /// lists the whole library, the first `browseCount` icons of it.
    void Search(const std::vector<std::string>& queries, int style = -1, size_t browseCount = 0);
    /// Browsing a whole library: how many icons it has (0 when not browsing).
    size_t BrowseTotal() const { return m_browseTotal; }
    /// Drop the results (and pending downloads); the next Search runs again.
    void Clear();
    /// Clear() and forget the index, e.g. after its cached files were deleted.
    void Reset();

    /// Queue thumbnail downloads; call once per frame.
    void Pump(int thumbSize);

    const std::vector<Tile>& Tiles() const { return m_tiles; }
    /// True once every tile finished and none has a picture worth showing.
    bool NothingToShow() const;

private:
    void Run();
    void OnThumbnail(size_t i, bool ok, const Image& img);

    JobPool& m_jobs;
    std::shared_ptr<const IconIndex> m_index;
    bool m_indexLoading = false;
    uint64_t m_indexGen = 0;           // bumps on Reset; an index still loading from before is dropped
    std::string m_indexError;
    struct Request {
        std::vector<std::string> queries;
        int style = -1;
        size_t browseCount = 0;
        bool Browsing() const { return style >= 0 && (queries.empty() || queries[0].empty()); }
        bool operator==(const Request& o) const { return queries == o.queries && style == o.style && browseCount == o.browseCount; }
    };
    Request m_wanted;                  // last request
    Request m_ran;                     // the request the current tiles belong to
    size_t m_browseTotal = 0;
    std::vector<Tile> m_tiles;
    uint64_t m_gen = 0;                // bumps when tiles are replaced; late downloads are dropped
    int m_inFlight = 0;
    int m_thumbSize = 0;
};
