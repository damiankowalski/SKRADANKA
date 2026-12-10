-- A sheet of paper with writing on the pixel HUD: a readable held up to the eyes (Scripts/World/Readable.lua) and the
-- picture lab's note. The paper is a picture (ui.image, e.g. ArtStudio's Textures/Pictures/note_paper.png); the text
-- is the game's, wrapped to the sheet's width (ui.text_width), so it reads crisply and can change without a new picture.

local Paper = {}

Paper.INK = { 0.24, 0.15, 0.08, 0.95 }
Paper.TINT = { 1, 0.93, 0.8, 1 } -- the paper a little warmer, as under candlelight
Paper.ASPECT = 0.77 -- width / height of a sheet

-- Words in lines no wider than width at text scale; a "|" in the text starts a new paragraph (an empty line between).
function Paper.wrap(text, width, scale)
    local lines = {}
    local first = true
    for paragraph in string.gmatch((text or "") .. "|", "([^|]*)|") do
        if not first then lines[#lines + 1] = "" end
        first = false
        local line = ""
        for word in string.gmatch(paragraph, "%S+") do
            local candidate = line == "" and word or line .. " " .. word
            if line ~= "" and ui.text_width(candidate, scale) > width then
                lines[#lines + 1] = line
                line = word
            else
                line = candidate
            end
        end
        if line ~= "" then lines[#lines + 1] = line end
    end
    return lines
end

-- The sheet (x, y, w, h) with the paper picture, the text and a signature at the bottom right. A missing picture
-- draws a plain sheet instead. Returns whether every line fits inside the margins (lines and height).
function Paper.draw(paper, text, signature, x, y, w, h, scale)
    scale = scale or 2.2
    if not (paper and paper ~= "" and ui.image(paper, x, y, w, h, Paper.TINT)) then
        ui.rect(x, y, w, h, { 0.78, 0.72, 0.58, 1 })
    end
    local margin = w * 0.1
    local room = w - 2 * margin
    local lines = Paper.wrap(text, room, scale)
    if signature and signature ~= "" then
        lines[#lines + 1] = ""
        lines[#lines + 1] = signature
    end
    local step = 18 * scale
    local top = y + h * 0.14
    local fits = top + #lines * step <= y + h - margin * 0.5
    for index, line in ipairs(lines) do
        local width = ui.text_width(line, scale)
        if width > room then fits = false end
        local signed = signature and signature ~= "" and index == #lines
        ui.text(signed and x + w - margin - width or x + margin, top + (index - 1) * step, line, scale, Paper.INK)
    end
    return fits, lines
end

return Paper
