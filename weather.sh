#!/bin/bash
# Prints "AMOUNT WIND" for the snow from the weather outside: how much falls,
# where 1 is starlink.com's, and the wind to the right, in pixels a second.
# Asks what Omarchy's own weather panel asks, about the same place.
place=$(cat ~/.local/state/omarchy/settings/weather.json 2>/dev/null)
coordinates='select((.latitude // "" | tostring) != "" and (.longitude // "" | tostring) != "") | "latitude=\(.latitude | tonumber)&longitude=\(.longitude | tonumber)"'
where=$(jq -r "$coordinates" <<< "$place" 2>/dev/null)
[[ -n $where ]] || where=$(curl -fsS --max-time 5 --max-filesize 100000 https://geo.omarchy.org/ | jq -r "$coordinates") || exit 1
[[ -n $where ]] || exit 1

curl -fsS --max-time 10 --max-filesize 100000 "https://api.open-meteo.com/v1/forecast?$where&current=weather_code,wind_speed_10m,wind_direction_10m" |
  jq -er '.current | (.weather_code | tonumber) as $code
    | (if [75, 86] | index($code) then 2
       elif $code == 73 then 1.6
       elif [71, 77, 85] | index($code) then 1.25
       else 0.65 end) as $amount
    | ((.wind_direction_10m | tonumber) * 3.14159 / 180 | sin) as $from
    | "\($amount) \(-$from * (.wind_speed_10m | tonumber) * 1.2 | round)"'
