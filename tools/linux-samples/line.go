package main

import (
	"bufio"
	"crypto/sha256"
	"fmt"
	"io"
	"net"
	"os"
	"strings"
	"sync"
)

func fail(err error) {
	fmt.Println("go-line:", err)
	os.Exit(1)
}

func main() {
	line, err := net.Dial("tcp", os.Args[1])
	if err != nil {
		fail(err)
	}
	fmt.Fprintf(line, "GET %s HTTP/1.0\r\n\r\n", os.Args[2])
	in := bufio.NewReader(line)
	for {
		text, err := in.ReadString('\n')
		if err != nil {
			fail(err)
		}
		if strings.TrimSpace(text) == "" {
			break
		}
	}
	sum := sha256.New()
	n, err := io.Copy(sum, in)
	if err != nil {
		fail(err)
	}
	door, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		fail(err)
	}
	var all sync.WaitGroup
	good := make(chan bool, 8)
	for i := 0; i < 8; i++ {
		all.Add(2)
		go func() {
			defer all.Done()
			c, err := door.Accept()
			if err == nil {
				io.Copy(c, c)
				c.Close()
			}
		}()
		go func() {
			defer all.Done()
			c, err := net.Dial("tcp", door.Addr().String())
			if err != nil {
				return
			}
			said := strings.Repeat(fmt.Sprint(i), 100000)
			go func() {
				io.WriteString(c, said)
				c.(*net.TCPConn).CloseWrite()
			}()
			heard, _ := io.ReadAll(c)
			good <- string(heard) == said
		}()
	}
	all.Wait()
	_, err = net.LookupHost("nobody.invalid")
	fmt.Printf("go-line: %d bytes, sha256 %x, %d lines at home, %v\n", n, sum.Sum(nil)[:8], len(good), err)
}
