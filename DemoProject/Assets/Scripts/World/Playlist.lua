-- A playlist on an AudioSource: its clips one after another, in a shuffled order (the scene's seed), starting again
-- once every clip has played. The tavern's music (Tools/BuildDemoProject.py, build_tavern).

local Playlist = {
    Properties = {
        clips = "",    -- comma separated clip paths, relative to the asset directory
    }
}

local function shuffled(list)
    local order = {}
    for i, clip in ipairs(list) do order[i] = clip end
    for i = #order, 2, -1 do
        local j = math.random(i)
        order[i], order[j] = order[j], order[i]
    end
    return order
end

function Playlist:on_create()
    self.list = {}
    for clip in string.gmatch(self.clips, "[^,%s]+") do table.insert(self.list, clip) end
    self.order = {}
    self.index = 0
    if #self.list == 0 then
        log.warn("Playlist: no clips on " .. self.entity:get_name())
        return
    end
    self.entity:set("AudioSource", { Loop = false })
    self:next()
end

function Playlist:next()
    self.index = self.index + 1
    if self.index > #self.order then
        self.order = shuffled(self.list)
        self.index = 1
    end
    self.current = self.order[self.index]
    self.entity:set("AudioSource", { Clip = self.current })
    -- No audio device (headless runs, tests): keep the clip set and stop trying.
    self.silent = not audio.play(self.entity)
end

function Playlist:on_update(dt)
    if #self.list > 0 and not self.silent and not audio.is_playing(self.entity) then
        self:next()
    end
end

return Playlist
