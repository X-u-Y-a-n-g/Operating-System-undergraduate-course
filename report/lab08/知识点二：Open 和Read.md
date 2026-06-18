
# 知识点2:两个系统调用执行过程

## Open系统调用的执行过程

我们从用户空间一直看到底层SFS的实现，通过整个调用路径让你明白Open的执行过程。

第一站，我们要打开一个文件，调用用户态的`open`函数，根据我们操作系统课上的知识点，这个函数会触发一个系统调用中断，进入内核态。对应的中断号和调用类型找到对应的系统调用处理函数`sysfile_open`。

+ `sysfile_open`在表层拿到的只有：文件路径和打开标志。查看路径合法性后，调用了`file_open`函数。

第一站和第二站之间的转换：从系统调用处理函数`sysfile_open`到文件系统接口函数`file_open`。

+ `file_open`：首先解析并确认打开标志，接着我们拿到空闲的文件描述符`fd`并且绑定我们要访问的文件结构踢`file struct`，接着我们需要定位文件在磁盘上的位置（也就是找到inode），所以调用了`vfs_lookup`函数。拿到inode后，根据不同的打开模式更改文件当前偏移量pos，最后返回文件描述符`fd`。

第二站，从文件系统接口函数`file_open`到虚拟文件系统接口函数`vfs_open`。

+ `vfs_open`：这个函数是VFS的接口实现，首先调用`vfs_lookup`函数找到对应的inode，然后调用`vop_open`函数打开文件。
+ `vsf_lookup`：这是一个针对目录的查找函数，首先调用get_device函数，并进一步调用vfs_get_bootfs函数（其实调用了）来找到根目录“/”对应的inode。接着通过调用`vop_lookup`函数来查找到根目录“/”下对应文件sfs_filetest1的索引节点，，如果找到就返回此索引节点。

由于“.vop_lookup = sfs_lookup”，所以调用的是`sfs_lookup`函数。

第三站，从虚拟文件系统接口函数`vop_lookup`到具体文件系统实现函数`sfs_lookup`。为简化代码，sfs_lookup函数中并没有实现能够对多级目录进行查找的控制逻辑，

+ `sfs_lookup`：调用sfs_lookup_once查找以根目录下的文件sfs_filetest1所对应的inode节点。
+ `sfs_lookup_once`：调用`sfs_dirent_search_nolock`函数来查找与路径名匹配的目录项，如果找到目录项，则根据目录项中记录的inode所处的数据块索引值找到路径名对应的SFS磁盘inode，并读入SFS磁盘inode对的内容，创建SFS内存inode。

## Read系统调用的执行过程

我们再从用户空间一直看到底层SFS的实现，通过整个调用路径让你明白Read的执行过程。

第一站，用户进程调用用户态的`read（fd，data，len）`函数，根据我们操作系统课上的知识点，这个函数会触发一个系统调用中断，进入内核态。对应的中断号和调用类型找到对应的系统调用处理函数`sys_read`。

+ `sys_read`：进一步调用sysfile_read内核函数，进入到文件系统抽象层。

第二站，从VFS表层封装`sysfile_read`到文件系统接口函数`file_read`。

+ `sysfile_read`：循环读取文件，每次读取buffer大小。每次循环中，先检查剩余部分大小，若其小于4096字节，则只读取剩余部分的大小。然后调用`file_read`函数（详细分析见后）将文件内容读取到buffer中，alen为实际大小。调用copy_to_user函数将读到的内容拷贝到用户的内存空间中，调整各变量以进行下一次循环读取，直至指定长度读取完成。
+ `file_read`：函数首先调用fd2file函数找到对应的file结构，并检查是否可读。调用filemap_acquire函数使打开这个文件的计数加1。调用vop_read函数将文件内容读到iob中。最后调用filemap_release函数使打开这个文件的计数减1，若打开计数为0，则释放file。

第三站，由于`file->f_op->vop_read = sfs_read`，所以调用的是具体文件系统实现函数`sfs_read`。

`sfs_read` -> `sfs_io` -> 寻找并拿到sfs_inode后 -> `sfs_io_nolock` -> `sfs_bmap_load_nolock` -> `sfs_bmap_get_nolock` -> 读取数据块到iob中。

