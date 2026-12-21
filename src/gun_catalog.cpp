#include "gun_catalog.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <set>
#include <map>

namespace gun39 {
namespace {
using Json=nlohmann::json;
using Strings=std::vector<std::string>;
using Pairs=std::vector<std::pair<std::string,std::string>>;
const Json& catalog() {
    static const auto all=[] {
        static constexpr const char* pieces[]={
#include "gun_catalog_data.inc"
        };
        std::string source;
        for (const auto* piece:pieces) source+=piece;
        return Json::parse(source);
    }();
    return all;
}
const Json* lookup(std::string_view id) {
    const auto& guns=catalog().at("guns");
    const auto it=guns.find(id);
    return it==guns.end()?nullptr:&*it;
}
const std::string& str(const Json& v) { return v.get_ref<const std::string&>(); }
std::string signature(Strings keys) {
    std::sort(keys.begin(),keys.end());
    std::string result;
    for (const auto& key:keys) { if (!result.empty()) result+=' '; result+=key; }
    return result;
}
bool contains(const Strings& ids,const std::string& id) {
    return std::find(ids.begin(),ids.end(),id)!=ids.end();
}
struct Fitting {
    const Json* host{};
    std::array<int,7> role{-1,-1,-1,-1,-1,-1,-1};
    Pairs blocked;
};
// Choose a valid physical position for multi-position accessories. A new
// host always starts with unoccupied rails, including after a preview.
Fitting fit(const Json& gun,const Strings& ids) {
    Fitting result;
    const auto& hosts=gun.at("hosts");
    if(hosts.empty()) return result;
    const auto& base=hosts.front();
    result.host=&base;
    Strings owners;
    for(const auto& host:hosts)
        if(!str(host[0]).empty() && contains(ids,str(host[0]))) {
            owners.push_back(str(host[0]));
            result.host=&host;
        }
    // The archive explicitly demonstrates several multi-parent assemblies.
    // Never grant arbitrary pairs of alternate bodies from independent samples.
    if(owners.size()>1) {
        const auto& examples=gun.at("bundles");
        const bool approved=std::any_of(examples.begin(),examples.end(),[&](const auto& set){
            return std::all_of(owners.begin(),owners.end(),[&](const auto& id){
                return std::find(set.begin(),set.end(),id)!=set.end();
            });
        });
        if(!approved)result.blocked.emplace_back(owners.front(),owners.back());
    }
    const auto& options=(*result.host)[2];
    std::vector<std::vector<int>> choices;
    for(const auto& id:ids) {
        std::vector<int> matches;
        for(int i=0;i<static_cast<int>(options.size());++i)
            if(str(options[i][0])==id) matches.push_back(i);
        if(matches.empty()) {
            if(result.host!=&base && std::any_of(base[2].begin(),base[2].end(),
                [&](const auto& opt){return str(opt[0])==id;}))
                result.blocked.emplace_back(str((*result.host)[0]),id);
            continue;
        }
        choices.push_back(std::move(matches));
    }
    if(choices.empty())return result;
    std::pair<int,int> failure{-1,-1};
    auto assign=[&](auto&& self,std::size_t next)->bool{
        if(next==choices.size())return true;
        for(int i:choices[next]){
            auto& slot=result.role.at(options[i][1].get<unsigned>());
            int occupied=slot;
            if(occupied<0) for(const auto& pair:(*result.host)[3]){
                int a=pair[0].get<int>(),b=pair[1].get<int>();
                if(b==i)std::swap(a,b);
                if(a==i&&std::find(result.role.begin(),result.role.end(),b)!=result.role.end()){
                    occupied=b;break;
                }
            }
            if(occupied>=0){failure={occupied,i};continue;}
            slot=i;
            if(self(self,next+1))return true;
            slot=-1;
        }
        return false;
    };
    if(!assign(assign,0) && failure.first>=0)
        result.blocked.emplace_back(str(options[failure.first][0]),str(options[failure.second][0]));
    return result;
}
using Layers=std::vector<std::pair<std::string,std::string>>;
Layers readLayers(const Json& row) {
    Layers layers;
    for(const auto& layer:row) layers.emplace_back(str(layer[0]),str(layer[1]));
    return layers;
}
Appearance flatten(const Layers& layers) {
    Appearance result;
    for(const auto& [k,file]:layers) {
        result.keys.push_back(k);
        result.layers.push_back("png/"+file+".png");
    }
    result.valid=contains(result.keys,"body");
    return result;
}
}
bool isExpansion(std::string_view itemId) {
    static constexpr std::string_view extra[]={
#include "native_weapon_data.inc"
    };
    return std::binary_search(std::begin(extra),std::end(extra),itemId);
}
bool missingMount(std::string_view gunId,std::string_view partId,const Strings& ids){
    if(!isExpansion(partId))return false;
    const auto* gun=lookup(gunId);
    if(!gun)return false;
    const auto& rules=gun->at("any");
    auto found=rules.find(partId);
    return found!=rules.end() && std::none_of(found->begin(),found->end(),
        [&](const auto& req){return contains(ids,str(req));});
}
Pairs conflicts(std::string_view gunId,const Strings& partIds) {
    if(partIds.size()<2 || std::none_of(partIds.begin(),partIds.end(),isExpansion))return {};
    const auto* gun=lookup(gunId);
    if(!gun)return {};
    Strings ids=partIds;
    const auto& aliases=gun->at("aliases");
    for(auto& id:ids)
        if(aliases.contains(id))id=str(aliases.at(id));
    auto result=fit(*gun,ids).blocked;
    for(auto& [a,b]:result)for(std::size_t i=0;i<ids.size();++i) {
        if(ids[i]==a)a=partIds[i];
        if(ids[i]==b)b=partIds[i];
    }
    for(const auto& id:ids)if(id.starts_with("item.component.")&&!isExpansion(id))
        for(const auto& other:partIds)if(isExpansion(other))result.emplace_back(id,other);
    return result;
}
Appearance resolve(std::string_view gunId,const Strings& partIds) {
    const auto* gun=lookup(gunId);
    if(!gun)return {};
    const auto& rows=gun->at("rows");
    Strings ids;
    for(auto id:partIds) {
        const auto& aliases=gun->at("aliases");
        if(aliases.contains(id))id=str(aliases.at(id));
        else if(id.starts_with("item.magazine.") && !rows.contains(id))continue;
        ids.push_back(id);
    }
    std::sort(ids.begin(),ids.end());
    for(const auto& id:ids)if(missingMount(gunId,id,ids))return {};
    if(auto it=rows.find(signature(ids));it!=rows.end())return flatten(readLayers(*it));
    const auto slots=fit(*gun,ids);
    if(!slots.blocked.empty())return {};
    auto layers=readLayers(slots.host?(*slots.host)[1]:rows.at(""));
    auto remove=[&](const std::string& key){std::erase_if(layers,[&](const auto& l){return l.first==key;});};
    const auto attached=[&](const auto& id){
        if(!slots.host)return false;
        if(str((*slots.host)[0])==id)return true;
        for(int i:slots.role) if(i>=0 && str((*slots.host)[2][i][0])==id)return true;
        return false;
    };
    // Derive each change against its *own* parent, never stack whole guns.
    for(int phase=0;phase<2;++phase)for(const auto& id:ids) {
        if(attached(id))continue;
        auto change=rows.find(id),parent=rows.find("");
        for(const auto& p:ids)if(p!=id&&rows.contains(p)) {
            auto pair=rows.find(signature({p,id}));
            if(pair!=rows.end() && !rows.contains(id)){parent=rows.find(p);change=pair;break;}
        }
        if(change==rows.end())return {};
        if((parent!=rows.find(""))!=(phase==1))continue;
        auto before=readLayers(*parent),after=readLayers(*change);
        for(const auto& l:before)if(std::find(after.begin(),after.end(),l)==after.end())remove(l.first);
        for(const auto& l:after)if(std::find(before.begin(),before.end(),l)==before.end()){
            auto existing=std::find_if(layers.begin(),layers.end(),[&](const auto& e){return e.first==l.first;});
            if(existing!=layers.end())*existing=l;
            else {
                auto pos=std::find(after.begin(),after.end(),l);
                auto at=layers.end();
                while(++pos!=after.end() && at==layers.end())
                    at=std::find_if(layers.begin(),layers.end(),[&](const auto& e){return e.first==pos->first;});
                layers.insert(at,l);
            }
        }
    }
    constexpr const char* roles[]={"muzzle","top","middle","bottom","foregrip","bipod","pouch"};
    for(int k=0;k<7;++k)if(slots.role[k]>=0){
        if(k==0)remove("tip");
        if(k==5)remove("fixed");
        layers.emplace_back(roles[k],str((*slots.host)[2][slots.role[k]][2]));
    }
    return flatten(layers);
}
}
