#pragma once
#include "catalog.hpp"
#include "progress.hpp"

// Frontend cursors index only entries present on the current page. The
// underlying arrays stay in Vita sort order and retain the original IDs.
namespace sgpplay {
template<unsigned N>
struct Choices {
    std::array<unsigned,N> indices{};
    unsigned count{},cursor{};

    void add(unsigned index,unsigned preferred) {
        if(index==preferred)cursor=count;
        indices[count++]=index;
    }
    unsigned selected() const { return indices[cursor]; }
    void step(int direction) {
        if(count)cursor=(int(cursor)+int(count)+direction)%int(count);
    }
};
using TrackChoices=Choices<tracks.size()>;

inline TrackChoices race_tracks(unsigned preferred) {
    TrackChoices list;
    for(unsigned i=0;i<tracks.size();++i)
        if(track_available(tracks[i].id))list.add(i,preferred);
    return list;
}

struct VehicleChoices {
    struct Group : Choices<cars.size()> { unsigned category{}; };
    std::array<Group,car_categories.size()> groups{};
    unsigned count{},active{};

    const Group &group() const { return groups[active]; }
    unsigned selected() const { return group().selected(); }
    void step(int horizontal,int vertical) {
        if(!count)return;
        if(vertical)active=(int(active)+int(count)+vertical)%int(count);
        else groups[active].step(horizontal);
    }
};

inline bool offered_car(unsigned index,bool exchange,unsigned budget) {
    const auto model=cars[index].model;
    if(!car_available(model))return false;
    return mode()!=Mode::championship ||
           ((!exchange || model!=series().model) && car_price(model)<=budget);
}

// initialize_car_page_451700 omits an entire class when no eligible model
// remains. Filter *before* grouping, including the championship price test.
inline VehicleChoices race_cars(unsigned preferred,bool exchange,unsigned budget) {
    VehicleChoices list;
    for(unsigned i=0;i<cars.size();++i) {
        if(!offered_car(i,exchange,budget))continue;
        const auto category=cars[i].category;
        if(!list.count || list.groups[list.count-1].category!=category)
            list.groups[list.count++].category=category;
        auto &group=list.groups[list.count-1];
        group.add(i,preferred);
        if(i==preferred)list.active=list.count-1;
    }
    return list;
}

// PageCatalog ignores mode and budget. Show earned boxes first, then
// anonymous question marks up to the full size of each collection.
inline TrackChoices catalogue_order(bool circuits) {
    TrackChoices list;
    static_assert(cars.size()<=tracks.size());
    if(circuits) {
        for(unsigned i=0;i<tracks.size();++i)
            if(track_unlocked(tracks[i].id))list.add(i,0);
    } else {
        for(unsigned i=0;i<cars.size();++i)
            if(car_unlocked(cars[i].model))list.add(i,0);
    }
    return list;
}
} // namespace sgpplay
