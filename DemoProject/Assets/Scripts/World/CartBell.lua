-- The small bell by the kitchen's back door: F rings it, and a guard comes for the leftovers cart
-- (Scripts/World/Cart.lua). A household chore, not the alarm bell the servants run to: nobody takes it for trouble,
-- so it makes no noise the guards would look into.

local CartBell = {
    Properties = {
        cart = "LeftoversCart",
        volume = 0.35,
    }
}

function CartBell:on_create()
    self.is_cart_bell = true
    self.cart_entity = scene.find(self.cart)
    self.rung = 0
    self.use_prompt = "ring for the leftovers cart"
end

function CartBell:on_use(user)
    self.rung = self.rung + 1
    audio.play_at("Audio/Bell.wav", self.entity:get_position() + vec3(0, 2, 0), self.volume)
    local cart = self.cart_entity and self.cart_entity:valid() and self.cart_entity:script()
    if cart then cart:call() end
end

return CartBell
