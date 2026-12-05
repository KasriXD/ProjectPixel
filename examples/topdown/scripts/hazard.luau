-- Hazard: sends the player back to its spawn point (or the last checkpoint)
-- when it touches this entity.
--
-- Attach to an entity with a trigger BoxCollider: spikes, lava, enemies.

local Hazard = {}

function Hazard:TriggerEnter(other)
    if other:hasComponent("Player") then
        -- A strong buzz for the player who was hit (their phone or gamepad;
        -- docs/input-devices.md#vibration).
        Input.vibrate(0.8, 0.25, other)
        other:respawn()
    end
end

return Hazard
