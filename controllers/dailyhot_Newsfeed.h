#pragma once

#include <chrono>
#include <mutex>
#include <unordered_map>
#include <drogon/HttpController.h>

using namespace drogon;

namespace dailyhot
{
struct Parameter{
    int typeVal;
};

class Newsfeed : public HttpController<Newsfeed>
{
  public:
    Newsfeed();

    METHOD_LIST_BEGIN
    // use METHOD_ADD to add your custom processing function here;
    // METHOD_ADD(Newsfeed::get, "/{2}/{1}", Get); // path is /dailyhot/Newsfeed/{arg2}/{arg1}
    // METHOD_ADD(Newsfeed::your_method_name, "/{1}/{2}/list", Get); // path is /dailyhot/Newsfeed/{arg1}/{arg2}/list
    ADD_METHOD_TO(Newsfeed::Calendar, "/feed/calendar/date?month={month}&day={day}", Get);
    ADD_METHOD_TO(Newsfeed::UpdateHotList, "/feed/{src}/new", Get);
    ADD_METHOD_TO(Newsfeed::GetHotList, "/feed/{src}", Get);

    METHOD_LIST_END
    // 为了避免频繁请求官方数据，默认对数据做了缓存处理，默认为 1 小时；
    // 缓存时间可通过 custom_config 中的 cache_ttl / feed_src[].cache_ttl 配置
    // 后接 ?type={type}指定类别获取不同的排行榜
    Task<> GetHotList(HttpRequestPtr req, 
                      std::function<void (const HttpResponsePtr &)> callback, 
                      std::string source, dailyhot::Parameter param) const;
    
    // 直接从服务端拉取最新数据，不会从本地缓存中读取；
    // 但拉取失败后短时间内不再重试，此时会返回 Redis 中已有的数据
    Task<> UpdateHotList(HttpRequestPtr req, 
                         std::function<void (const HttpResponsePtr &)> callback, 
                         std::string source) const;

    // 特殊接口：历史上的某天 /calendar/date?month=01&day=01
    // 月份和日期必须是两位数
    Task<> Calendar(HttpRequestPtr req, 
                    std::function<void (const HttpResponsePtr &)> callback, 
                    std::string month, std::string day);

  private:
    // 通过网络请求获取数据并解析；
    // 获取不到有效数据时，返回 Redis 中已有的数据，并在短时间内不再重试
    Task<Json::Value> FetchNewData(const std::string& src, 
            const std::string& type = std::string()) const;

    std::string GetTypeId(const std::string& src, int type_val) const;

    // 缓存过期时间（秒），可通过 custom_config 配置：
    // feed_src[].cache_ttl 为单个来源的缓存时间，
    // cache_ttl 为所有来源的默认值，默认为 3600 秒
    int64_t GetCacheTtl(const std::string& src) const;

    // 从 Redis 中读取缓存数据，读取失败或没有数据时返回空 Json
    Task<Json::Value> LoadCache(const std::string& key) const;

    // 获取不到新数据时的降级处理：优先返回 Redis 中已有的数据，否则返回错误信息
    Task<Json::Value> FallbackToCache(const std::string& key, 
            const Json::Value& errorResp) const;

    // 判断数据是否有效：data 必须是非空数组
    static bool HasValidData(const Json::Value& content);

    // 上游请求失败后的重试间隔（秒），
    // 可通过 custom_config.retry_interval 配置，默认为 300 秒
    static int64_t GetRetryInterval();

    // 判断 key 是否处于上次请求失败后的冷却时间内；
    // 处于冷却时间时返回 true，并通过 lastError 和 retryAfter 返回上次的错误信息和剩余秒数
    static bool InRetryCooldown(const std::string& key, 
            Json::Value& lastError, int64_t& retryAfter);

    // 记录 key 的请求失败时间和错误信息
    static void RecordFailure(const std::string& key, const Json::Value& errorResp);

    // 请求成功后清除 key 的失败记录
    static void ClearFailure(const std::string& key);

    // 从本地数据中随机读取一条一言
    HttpResponsePtr PickHitokoto() const;

    // 上游请求失败的记录
    struct FetchFailure {
        std::chrono::steady_clock::time_point failTime;
        Json::Value error;
    };
    static std::mutex s_failureMutex;
    static std::unordered_map<std::string, FetchFailure> s_failures;
};
}

namespace drogon
{
// 获取请求路径后面的所有参数
template <>
inline dailyhot::Parameter fromRequest(const HttpRequest &req)
{
    const std::string val_str = req.getParameter("type");
    dailyhot::Parameter input;
    if (val_str.empty() == false)
    {
        input.typeVal = std::stoi(val_str);
    }
    return input;
}
}