// Arasan SDHCI 5.1 driver
@#SDHCI is[#Boot/MMC] {
  @#Regs packed {
    @.saddr(offset:0)[i4]
    @.blksiz(offset:4)[i2]
    @.blkcnt(offset:6)[i2]
    @.arg(offset:8)[i4]
    @.transmod(offset:c)[i2]
    @.cmd(offset:e)[i2]
    @.resp0(offset:10)[i4]
    @.resp1(offset:14)[i4]
    @.resp2(offset:18)[i4]
    @.resp3(offset:1c)[i4]
    @.buffer(offset:20)[i4]
    @.prests(offset:24)[i4]
    @.hostctrl1(offset:28)[i1]
    @.pwrctrl(offset:29)[i1]
    @.blkgapctrl(offset:2a)[i1]
    @.clkctrl(offset:2c)[i2]
    @.timeout(offset:2e)[i1]
    @.swrst(offset:2f)[i1]
    @.norintsts(offset:30)[i2]
    @.errintsts(offset:32)[i2]
    @.norintstsena(offset:34)[i2]
    @.errintstsena(offset:36)[i2]
    @.norintsige(offset:38)[i2]
    @.errintsige(offset:3a)[i2]
    @.acmderrsts(offset:3c)[i2]
    @.hostctrl2(offset:3e)[i2]
    @.cap(offset:40)[i8]
    @.feacmd(offset:50)[i2]
    @.feerrint(offset:52)[i2]
    @.admaersts(offset:54)[i2]
    @.admaaddr(offset:56)[i4]
    @.pvalinit(offset:60)[i2]
    @.pvalds(offset:62)[i2]
    @.pvahs(offset:64)[i2]
    @.pvalsdri2(offset:66)[i2]
    @.pvalsdr25(offset:68)[i2]
    @.pvalsdr50(offset:6a)[i2]
    @.pvalsdr104(offset:6c)[i2]
    @.pvalddr50(offset:6e)[i2]
    @.boottimeout(offset:70)[i4]
    @.pvalhs400(offset:74)[i2]
    @.vendor(offset:78)[i2]
    @.slotintsts(offset:fc)[i2]
    @.version(offset:fe)[i2]
    @.cqver(offset:200)[i4]
    @.cqcap(offset:204)[i4]
    @.cqcfg(offset:208)[i4]
    @.cqctrl(offset:20c)[i4]
    @.cqintsts(offset:210)[i4]
    @.cqintstsen(offset:214)[i4]
    @.cqintsigen(offset:218)[i4]
  }
  @.regs[#Boot/MMC/SDHCI/Regs]
  @%do_cmd: $method (req[#Boot/MMC/Req])[i4] {
    @mmc: .regs
    $if $ !check_err (mmc) {
      $debug (`Err before cmd even started`)
      $return 0
    }
    // poll CmdInhibit | DatInhibit
    @mask: $bitv << 1 0 << 1 1
    //    := mask << 1 0
    $if $ ! #Help !try (
      10000
      $closure[bool] {
        $return $not = 0 $bit^ . mmc .prests mask
      }
    ) {
      $debug (`timeout poll status bits: `, . mmc .prests)
      $return 0
    }
    $if . req .data {
      := . mmc .blksiz $cast[i2] 200
      := . mmc .blkcnt $cast[i2] / . req .length_bytes 200
    }
    //      @transmod: << 1 1
    //      $if $not . req .write {
    //        := transmod $bitv transmod << 1 4 // Direction read
    //      }
    //      $if > . req .length_bytes 200 {
    //        := transmod $bitv transmod << 1 5 // multiple block
    //      }
    //      := . mmc .transmod transmod
    // TODO: AutoCmdEnable
    @cmd: << . req .cmd 0c
    := cmd $bitv cmd << 1 3 // CRC check
    $if = . req .response_length 1 {
      := cmd $bitv cmd 2 // 0b10: Response length 48
    }
    $if . req .data {
      := cmd $bitv cmd << 1 5 // Data present
    }
    $if !verbose {
      $debug (`Running command: `, cmd, . req .arg)
    }
    := . mmc .arg . req .arg
    := . mmc .cmd $cast[i2] cmd
    $ ! #Help !udelay (1000)
    $if $ !check_err (mmc) {
      $return 0
    }
    := mask 1 // CommandComplete
    //    $if . req . data {
    //      := mask 3 // CommandComplete | TransferComplete
    //    }
    $if $ ! #Help !try (
      10000
      $closure[bool] {
        $return $not = 0 $bit^ $cast[i4] . mmc .norintsts mask
      }
    ) {
      $debug (`cmd timeout`)
      $ !check_err (mmc)
      $return 0
    }
    $if !verbose {
      $debug (`Command complete: `, . mmc .norintsts)
    }
    $if . req .data {
      @bof: 0
      $if . req .write {
        $return 0
      }
      $else {
        $while {
          < bof . req .length_bytes
          $poke(4) . req .buffer bof . mmc .buffer
          := bof + bof 4
        }
      }
    }
    := . mmc .norintsts . mmc .norintsts
    //:= . mmc . errintstsena . mmc . errintstsena
    $return . req .length_bytes
  }
  @%init_emmc: $method[i4] {
    $get @regs
    := . regs .swrst $cast[i1] 1
    $if $ ! #Help !try (
      10000
      $closure[bool] {
        $return $not = 0 $bit^ $cast[i4] . regs .clkctrl 1
      }
    ) {
      $debug (`timeout software reset`)
      $return -1
    }
    // SDBusPower power on
    := . regs .pwrctrl $B01
    := . regs .timeout $B0e
    // InternalClockEnable = Stop
    := . regs .clkctrl $cast[i2] 0
    $ ! #Help !udelay (10000) // bootrom does this, don't know what else to do
    // InternalClockEnable = Start
    := . regs .clkctrl $cast[i2] 1
    $if $ ! #Help !try (
      10000
      $closure[bool] {
        $return = 0 $bit^ $cast[i4] . regs .clkctrl << 1 1
      }
    ) {
      $debug (`timeout poll clock stable`, . regs .clkctrl) // 0
      $return -1
    }
    := . regs .norintstsena $cast[i2] 0ff0003
    $if !verbose {
      $debug (. regs .version)
    }
    // Idle state
    %cmd_nodata (0, 0, 0)
    %send_op_cond
    $return 0
  }
  @%is_connected: $method[bool] {
    @mmc: .regs
    $return $not = 0 $bit^ . mmc .prests << 1 12
  }
  @!verbose: $true
  @!check_err: $function (mmc[#Boot/MMC/SDHCI/Regs])[bool] {
    @sts: $cast[i4] . mmc .errintsts
    $if $not = 0 $bit^ sts << 1 0c {
      $debug (`TargetRespErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 9 {
      $debug (`ADMAErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 8 {
      $debug (`AutoCMDErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 7 {
      $debug (`CurrentLimitErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 6 {
      $debug (`DataEndBitErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 5 {
      $debug (`DataCRCErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 4 {
      $debug (`DataTimeoutErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 3 {
      $debug (`CmdIndexErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 2 {
      $debug (`CmdEndBitErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 1 {
      $debug (`CmdCRCErr`)
      $return $true
    }
    $if $not = 0 $bit^ sts << 1 0 {
      $debug (`CmdTimeoutErr`)
      $return $true
    }
    $return $false
  }
  @!create: $function (base[i4], dtb_offset[i4])[|#Boot/MMC/SDHCI] {
    @mmc: $cast[#Boot/MMC/SDHCI/Regs] base
    @obj: :: *[|#Boot/MMC/SDHCI] {
      .dtb_offset: dtb_offset
      .is_spi: $false
      .regs: mmc
      .block_size_b: 200
      .block_count: $L0
      .name: `SDHCI`
    }
    % obj %init_emmc
    $return obj
  }
}
