package game

import (
	"testing"

	"prowalk/world"
)

// TestHollowLog: woodland landmarks include fallen logs, some with an animal in the hollow, and you can sit on one.
func TestHollowLog(t *testing.T) {
	g := New(7)
	g.Wandering = false
	logs, withAnimal := 0, 0
	var first world.Thing
	for cy := -40; cy < 40; cy++ {
		for cx := -40; cx < 40; cx++ {
			for _, th := range g.World.Landmark(cx, cy).Things() {
				switch th.Kind {
				case world.HollowLog:
					if logs == 0 {
						first = th
					}
					logs++
				case world.Rabbit, world.Fox:
					withAnimal++
				}
			}
		}
	}
	t.Logf("%d log landmarks in 6,400 cells, %d with an animal", logs, withAnimal)
	if logs == 0 || withAnimal == 0 {
		t.Fatal("expected log landmarks, some with animals")
	}
	g.Player.X, g.Player.Y = float64(first.WX)+6, float64(first.WY)+8
	g.camX, g.camY = g.Player.X, g.Player.Y
	g.Chunks.get(floorDiv(first.WX, CS), floorDiv(first.WY, CS))
	g.Update(Input{Sit: true})
	if !g.Player.Sitting || g.Player.Lift == 0 {
		t.Errorf("should sit on the log: %+v", g.Player)
	}
	shot(t, g, "log")
}
