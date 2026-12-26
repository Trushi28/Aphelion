package main

import (
	"crypto/sha256"
	"fmt"
	"io"
	"net/http"
	"os"
)

func main() {
	answer, err := http.Get(os.Args[1])
	if err != nil {
		fmt.Println("go-net:", err)
		os.Exit(1)
	}
	defer answer.Body.Close()
	sum := sha256.New()
	n, err := io.Copy(sum, answer.Body)
	if err != nil {
		fmt.Println("go-net:", err)
		os.Exit(1)
	}
	fmt.Printf("go-net: %d bytes, sha256 %x\n", n, sum.Sum(nil)[:8])
}
