// Command imgdiff compares two PNGs pixel by pixel and can write a heat map of where they differ.
package main

import (
	"flag"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"log"
	"os"
)

func load(p string) image.Image {
	f, err := os.Open(p)
	if err != nil {
		log.Fatal(err)
	}
	defer f.Close()
	img, err := png.Decode(f)
	if err != nil {
		log.Fatal(p, ": ", err)
	}
	return img
}

func main() {
	out := flag.String("diff", "", "write a heat map of differing pixels here")
	flag.Parse()
	a, b := load(flag.Arg(0)), load(flag.Arg(1))
	if a.Bounds() != b.Bounds() {
		fmt.Printf("size differs: %v vs %v\n", a.Bounds(), b.Bounds())
		os.Exit(2)
	}
	r := a.Bounds()
	heat := image.NewRGBA(r)
	n, worst := 0, 0
	for y := r.Min.Y; y < r.Max.Y; y++ {
		for x := r.Min.X; x < r.Max.X; x++ {
			c1, c2 := color.RGBAModel.Convert(a.At(x, y)).(color.RGBA), color.RGBAModel.Convert(b.At(x, y)).(color.RGBA)
			d := max(absd(c1.R, c2.R), absd(c1.G, c2.G), absd(c1.B, c2.B), absd(c1.A, c2.A))
			g := c1.R/4 + c1.G/4 + c1.B/4
			heat.SetRGBA(x, y, color.RGBA{g, g, g, 255})
			if d > 0 {
				n++
				worst = max(worst, d)
				heat.SetRGBA(x, y, color.RGBA{255, 0, 255, 255})
			}
		}
	}
	fmt.Printf("%d of %d pixels differ (%.3f%%), worst channel delta %d\n", n, r.Dx()*r.Dy(), 100*float64(n)/float64(r.Dx()*r.Dy()), worst)
	if *out != "" {
		f, _ := os.Create(*out)
		png.Encode(f, heat)
		f.Close()
	}
	if n > 0 {
		os.Exit(1)
	}
}

func absd(a, b uint8) int {
	if a > b {
		return int(a - b)
	}
	return int(b - a)
}
