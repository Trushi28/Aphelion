package main

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"sort"
	"strings"
	"sync"
	"time"
)

func main() {
	if len(os.Args) > 1 {
		text, _ := io.ReadAll(os.Stdin)
		fmt.Print(strings.ToUpper(string(text)))
		os.Exit(6)
	}
	var wg sync.WaitGroup
	var mu sync.Mutex
	squares := map[int]int{}
	for i := 0; i < 50; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			time.Sleep(time.Millisecond)
			mu.Lock()
			squares[i] = i * i
			mu.Unlock()
		}()
	}
	wg.Wait()
	keys := []int{}
	for k := range squares {
		keys = append(keys, k)
	}
	sort.Ints(keys)
	fmt.Println("go", len(keys), squares[keys[49]])
	if err := os.WriteFile("go.txt", []byte("from go"), 0644); err != nil {
		fmt.Println(err)
		os.Exit(1)
	}
	text, _ := os.ReadFile("go.txt")
	fmt.Println(string(text), os.Remove("go.txt"))
	r, w, _ := os.Pipe()
	go func() {
		time.Sleep(5 * time.Millisecond)
		w.Write([]byte("through a pipe"))
		w.Close()
	}()
	text, _ = io.ReadAll(r)
	fmt.Println(string(text))
	child := exec.Command("/proc/self/exe", "child")
	child.Stdin = strings.NewReader("to a child")
	out, err := child.Output()
	fmt.Println(string(out), err)
	defer func() { fmt.Println("recovered:", recover()) }()
	var nothing *int
	fmt.Println(*nothing)
}
