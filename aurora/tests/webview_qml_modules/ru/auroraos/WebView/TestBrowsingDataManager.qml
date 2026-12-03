pragma Singleton
import QtQuick 2.0

QtObject {
    property bool ready: true
    property int cacheClearCount: 0
    property bool lastSiteData: true
    property bool lastHttpCache: false
    function clearOverallBrowsingData(siteData, httpCache) {
        lastSiteData = siteData
        lastHttpCache = httpCache
        cacheClearCount++
    }
}
